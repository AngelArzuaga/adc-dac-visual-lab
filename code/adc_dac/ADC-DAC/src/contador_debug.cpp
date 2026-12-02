/*
  ATOM - Contador binario de depuracion (ESP32 DevKit V1)
  ======================================================================
  Sirve para probar el camino ESP32 -> J3 -> cable -> DAC sin depender
  del ADC: saca por A, B, C, D un codigo conocido y el LCD/Serie dicen
  que voltaje deberia dar el DAC.

  Se compila con su propio entorno de PlatformIO:
      pio run -e contador -t upload
  (el firmware normal es:  pio run -e esp32doit-devkit-v1 -t upload)

  Funcionamiento:
    - Cuenta 0..15 en bucle (A = MSB ... D = LSB).
    - Arranca en modo RAPIDO: 20 ms por paso -> la escalera completa dura
      320 ms. Para el osciloscopio: 1 V/div, 50 ms/div, disparo por flanco
      de bajada en CH1 a ~2.5 V.
      En modo rapido el LCD muestra un texto fijo y el Serie no imprime
      cada paso (si no, no alcanzaria la velocidad).
    - Boton CONVERTIR: pausa / reanuda.
    - LCD (modo lento o en pausa):
            fila 0 "ABCD 1010  n=10"   fila 1 "Vout 3.125V  RUN"
            Vout es el valor ideal 5 V * n / 16 de la escalera R-2R
            (el LM358 de salida le da ~7 % mas: ganancia 1 + 8.2k/120k).

  Comandos por el Monitor Serie (115200 baudios):
    p        pausa / reanuda
    + / -    un paso adelante / atras (tambien en pausa)
    0..9 a..f  fija ese codigo (hex) y pausa, p. ej. 'a' = 1010
    v        cambia la velocidad: 1 / 10 / 20 / 50 ms (rapidas)
                                  100 / 250 / 500 / 1000 / 2000 ms (lentas)
    w        modo "uno que camina": 1000 0100 0010 0001 (revisa cada linea)
    ?        ayuda

  Mientras corre, el ADC queda en reposo (rampa en reset, muestreando) y
  en modo lento por Serie se imprime tambien el nivel del comparador (D34).
*/

#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include "pines.h"

LiquidCrystal_I2C lcd(LCD_ADDR, 16, 2);

const uint32_t VELOCIDADES_US[] = {1000, 10000, 20000, 50000, 100000, 250000, 500000, 1000000, 2000000};
const int N_VEL = sizeof(VELOCIDADES_US) / sizeof(VELOCIDADES_US[0]);
const uint32_t LIMITE_RAPIDO_US = 100000;   // por debajo: sin LCD ni Serie por paso
const uint32_t T_REBOTE_MS = 30;

int indiceVel = 2;          // 20 ms por paso
bool pausado = false;
bool caminante = false;     // modo "uno que camina"
uint8_t codigo = 0;
uint8_t pasoCaminante = 0;
uint32_t tUltimoPaso = 0;   // en microsegundos

bool botonEstable = false, botonCrudoAnt = false;
uint32_t tCambioCrudo = 0;

byte bloque[8] = {
  B11111, B11111, B11111, B11111, B11111, B11111, B11111, B11111
};

// ----------------------------------------------------------------------

bool rapido() { return VELOCIDADES_US[indiceVel] < LIMITE_RAPIDO_US; }

void animacionInicio() {
  lcd.clear();
  lcd.setCursor(6, 0);
  const char nombre[] = "ATOM";
  for (int i = 0; i < 4; i++) {
    lcd.print(nombre[i]);
    delay(350);
  }
  delay(300);
  lcd.setCursor(2, 1);
  lcd.print("[          ]");
  for (int i = 0; i < 10; i++) {
    lcd.setCursor(3 + i, 1);
    lcd.write(byte(0));
    delay(200);
  }
  delay(500);
  lcd.clear();
}

void lcdFila(uint8_t fila, const char *txt) {
  char buf[17];
  snprintf(buf, sizeof(buf), "%-16s", txt);
  lcd.setCursor(0, fila);
  lcd.print(buf);
}

void bitsATexto(uint8_t c, char *out) {   // "ABCD" -> MSB primero
  for (int i = 0; i < 4; i++) out[i] = ((c >> (3 - i)) & 1) ? '1' : '0';
  out[4] = '\0';
}

void textoVelocidad(char *out, size_t n) {
  uint32_t us = VELOCIDADES_US[indiceVel];
  if (us < 1000000) snprintf(out, n, "%lu ms", (unsigned long)(us / 1000));
  else              snprintf(out, n, "%lu s", (unsigned long)(us / 1000000));
}

// Saca el codigo por los 4 pines a la vez (un solo registro del GPIO,
// asi no hay glitches entre bits en el osciloscopio). Todos son < 32.
void escribirPines(uint8_t c) {
  uint32_t set = 0, clr = 0;
  for (int i = 0; i < 4; i++) {
    if ((c >> i) & 1) set |= (1UL << PIN_BITS[i]);
    else              clr |= (1UL << PIN_BITS[i]);
  }
  GPIO.out_w1tc = clr;
  GPIO.out_w1ts = set;
}

// Pantalla fija del modo rapido
void pantallaRapida() {
  char vel[10], fila[17];
  textoVelocidad(vel, sizeof(vel));
  snprintf(fila, sizeof(fila), "RAPIDO %s/paso", vel);
  lcdFila(0, fila);
  lcdFila(1, caminante ? "Uno que camina" : "Escalera 0..15");
}

// Saca el codigo por los pines, actualiza LCD y Serie
void mostrar() {
  escribirPines(codigo);

  char bits[5], fila[17], volt[8];
  float v = codigo * 5.0f / 16.0f;
  bitsATexto(codigo, bits);
  dtostrf(v, 5, 3, volt);                                    // "3.125"

  snprintf(fila, sizeof(fila), "ABCD %s  n=%-2u", bits, codigo);
  lcdFila(0, fila);
  snprintf(fila, sizeof(fila), "Vout %sV %s", volt,
           pausado ? "STOP" : (caminante ? "WALK" : " RUN"));
  lcdFila(1, fila);

  Serial.print("n = ");
  if (codigo < 10) Serial.print(' ');
  Serial.print(codigo);
  Serial.print("   ABCD = ");
  Serial.print(bits);
  Serial.print("   Vout ideal = ");
  Serial.print(v, 3);
  Serial.print(" V   comp(D34) = ");
  Serial.print(digitalRead(PIN_COMP));
  if (pausado) Serial.print("   [pausa]");
  if (caminante) Serial.print("   [uno que camina]");
  Serial.println();
}

// Redibuja segun el modo actual
void refrescar() {
  if (rapido() && !pausado) {
    escribirPines(codigo);
    pantallaRapida();
  } else {
    mostrar();
  }
}

void avanzar(int paso) {
  if (caminante) {
    pasoCaminante = (pasoCaminante + 4 + paso) % 4;
    codigo = 0x8 >> pasoCaminante;          // 1000, 0100, 0010, 0001
  } else {
    codigo = (codigo + 16 + paso) % 16;
  }
  if (rapido() && !pausado) escribirPines(codigo);   // sin LCD ni Serie
  else mostrar();
}

void imprimirAyuda() {
  char vel[10];
  textoVelocidad(vel, sizeof(vel));
  Serial.println("Comandos: p = pausa  +/- = paso  0..f = fijar codigo  "
                 "v = velocidad  w = uno que camina  ? = ayuda");
  Serial.print("Velocidad: ");
  Serial.print(vel);
  Serial.print(" por paso");
  if (rapido()) {
    Serial.print("  (escalera completa = ");
    Serial.print(VELOCIDADES_US[indiceVel] * 16 / 1000);
    Serial.print(" ms; LCD y Serie quietos)");
  }
  Serial.println();
}

void revisarSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 'p') {
      pausado = !pausado;
      Serial.println(pausado ? ">> Pausa" : ">> Reanuda");
      tUltimoPaso = micros();
      refrescar();
    } else if (c == '+') {
      avanzar(+1);
    } else if (c == '-') {
      avanzar(-1);
    } else if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) {
      caminante = false;
      pausado = true;
      if (c <= '9')      codigo = c - '0';
      else if (c >= 'a') codigo = c - 'a' + 10;
      else               codigo = c - 'A' + 10;
      Serial.println(">> Codigo fijado (pausa). 'p' para seguir contando.");
      mostrar();
    } else if (c == 'v') {
      indiceVel = (indiceVel + 1) % N_VEL;
      Serial.print(">> ");
      imprimirAyuda();
      tUltimoPaso = micros();
      refrescar();
    } else if (c == 'w') {
      caminante = !caminante;
      pasoCaminante = 0;
      codigo = caminante ? 0x8 : 0;
      Serial.println(caminante ? ">> Uno que camina: 1000 0100 0010 0001"
                               : ">> Contador normal 0..15");
      refrescar();
    } else if (c == '?') {
      imprimirAyuda();
    }
  }
}

void revisarBoton() {
  uint32_t ahora = millis();
  bool crudo = (digitalRead(PIN_BOTON) == LOW);
  if (crudo != botonCrudoAnt) {
    botonCrudoAnt = crudo;
    tCambioCrudo = ahora;
  }
  if (crudo != botonEstable && ahora - tCambioCrudo >= T_REBOTE_MS) {
    botonEstable = crudo;
    if (botonEstable) {                       // al pulsar
      pausado = !pausado;
      Serial.println(pausado ? ">> Pausa (boton)" : ">> Reanuda (boton)");
      tUltimoPaso = micros();
      refrescar();
    }
  }
}

// ----------------------------------------------------------------------

void setup() {
  Serial.begin(115200);

  for (int i = 0; i < 4; i++) {
    pinMode(PIN_BITS[i], OUTPUT);
    digitalWrite(PIN_BITS[i], LOW);
  }
  pinMode(PIN_BOTON, INPUT_PULLUP);
  pinMode(PIN_COMP, INPUT);

  // ADC en reposo: rampa en reset y muestreando la entrada
  pinMode(PIN_CTRL1, OUTPUT);
  pinMode(PIN_CTRL2, OUTPUT);
  digitalWrite(PIN_CTRL2, HIGH);
  digitalWrite(PIN_CTRL1, HIGH);

  Wire.begin(PIN_SDA, PIN_SCL);
  lcd.init();
  lcd.backlight();
  lcd.createChar(0, bloque);
  animacionInicio();

  Serial.println();
  Serial.println("ATOM - Contador binario de depuracion (A = MSB, D = LSB)");
  imprimirAyuda();

  refrescar();
  tUltimoPaso = micros();
}

void loop() {
  revisarSerial();
  revisarBoton();

  uint32_t periodo = VELOCIDADES_US[indiceVel];
  if (!pausado && micros() - tUltimoPaso >= periodo) {
    tUltimoPaso += periodo;                   // paso fijo, sin acumular retraso
    if (micros() - tUltimoPaso > periodo) tUltimoPaso = micros();   // por si se atraso mucho
    avanzar(+1);
  }
}
