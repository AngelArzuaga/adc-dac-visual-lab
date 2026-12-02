/*
  ATOM - ADC de rampa de 4 bits + envio al DAC (ESP32 DevKit V1)
  ======================================================================

  Ciclo de conversion (continuo, cada PERIODO_CONV_MS):
    1. ctrl2 = ALTO -> U10B cerrado, C12 en corto (rampa en 0 V)
       ctrl1 = ALTO -> U10A cerrado, C11 sigue a la entrada (muestreo)
    2. ctrl1 = BAJO -> retencion (Vsh queda fijo)
    3. ctrl2 = BAJO -> arranca la rampa; se mide el tiempo hasta que el
                       comparador indica Vramp > Vsh
    4. tiempo -> codigo de 4 bits (0..15)
    5. ctrl2 = ALTO -> la rampa vuelve a 0 V
  Logica de control: ALTO en el ESP32 = switch del 4066 cerrado
  (el 74LS04 invierte y el 2N3904 vuelve a invertir).

  Envio al DAC (salidas A, B, C, D -> J3 -> DAC):
    - El ADC mide todo el tiempo y el LCD muestra la lectura en vivo,
      pero las salidas solo cambian segun el modo:
        MANUAL : se envia el ultimo codigo cada vez que se pulsa CONVERTIR.
        AUTO   : se envia cada conversion, sin pulsar nada.
    - Mantener CONVERTIR 5 s y soltarlo cambia de modo (MANUAL <-> AUTO).
      El LCD muestra el progreso mientras se mantiene pulsado.
    - Al encender arranca en MANUAL con las salidas en 0000.

  Orden de bits (segun la escalera R-2R del DAC):
    A = MSB (bit 3) ... D = LSB (bit 0)

  LCD 16x2 I2C (0x27):
    fila 0: "ADC 1011   3.47V"  lectura en vivo (bits + voltaje estimado)
    fila 1: "DAC 1010  MANUAL"  ultimo codigo enviado + modo

  Calibracion desde el Monitor Serie (115200 baudios). Se guarda en la
  memoria flash, asi que sobrevive a reinicios:
    '0' -> con 0 V en la entrada, guarda el tiempo de cero
    '5' -> con 5 V en la entrada, guarda el tiempo de fondo de escala
    'r' -> vuelve a los valores teoricos
    '?' -> muestra la calibracion actual y la ayuda
*/

#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <Preferences.h>
#include "pines.h"   // pines de la placa (compartidos con el contador de depuracion)

// ---------------- Tiempos ----------------
const uint32_t PERIODO_CONV_MS  = 100;   // muestreo entre conversiones (C11 = 1 uF, tau ~0.4 ms)
const uint32_t T_ASENTAR_US     = 50;    // espera tras abrir U10A
const uint32_t T_TIMEOUT_US     = 4000;  // si la rampa no cruza, se satura a 15
const uint32_t T_REBOTE_MS      = 30;    // antirrebote del boton
const uint32_t T_CAMBIO_MODO_MS = 5000;  // pulsacion larga para cambiar de modo
const uint32_t T_BARRA_MS       = 600;   // a partir de aqui se dibuja la barra de progreso
const uint32_t T_LCD_MS         = 200;   // refresco del LCD
const uint32_t T_SERIE_MS       = 250;   // refresco del Monitor Serie
const uint32_t T_AVISO_MS       = 1200;  // duracion de los avisos en el LCD

// ---------------- Calibracion ----------------
// Pendiente medida en la placa: 3.3 V cruzan a ~1171 us (~2.82 V/ms)
// -> 5 V en ~1775 us. (El calculo teorico daba ~2.65 V/ms / 1890 us.)
const uint32_t T_CERO_DEF = 0;
const uint32_t T_FULL_DEF = 1775;
uint32_t T_CERO_US = T_CERO_DEF;
uint32_t T_FULL_US = T_FULL_DEF;

// Nivel que entrega el comparador cuando Vramp supera a Vsh.
// Si ves que los codigos salen al reves, cambialo a LOW.
const int COMP_CRUZO = HIGH;

// ---------------- Estado ----------------
enum Modo { MANUAL, AUTO };
Modo modo = MANUAL;

struct Lectura {
  uint32_t t = 0;        // tiempo de rampa en us
  bool cruzo = true;     // false = timeout (entrada fuera de rango)
  uint8_t codigo = 0;    // 0..15
};
Lectura ultima;                  // ultima conversion
uint8_t codigoEnviado = 0;       // lo que hay en las salidas
uint32_t tUltimaConv = 0;

// Boton
bool botonEstable = false;       // true = pulsado (ya filtrado)
bool botonCrudoAnt = false;
uint32_t tCambioCrudo = 0;
uint32_t tInicioPulsacion = 0;

// LCD
LiquidCrystal_I2C lcd(LCD_ADDR, 16, 2);
Preferences prefs;
uint32_t tUltimoLcd = 0;
uint32_t tUltimoSerie = 0;
uint32_t avisoHasta = 0;         // mientras millis() < avisoHasta, la fila 1 muestra un aviso
char avisoTxt[17] = "";

byte bloque[8] = {
  B11111, B11111, B11111, B11111, B11111, B11111, B11111, B11111
};

// ======================================================================
//  LCD
// ======================================================================

// Escribe una fila completa (rellena con espacios) para no tener que limpiar la pantalla
void lcdFila(uint8_t fila, const char *txt) {
  char buf[17];
  snprintf(buf, sizeof(buf), "%-16s", txt);
  lcd.setCursor(0, fila);
  lcd.print(buf);
}

void bitsATexto(uint8_t codigo, char *out) {   // "ABCD" -> MSB primero
  for (int i = 0; i < 4; i++) out[i] = ((codigo >> (3 - i)) & 1) ? '1' : '0';
  out[4] = '\0';
}

void animacionInicio() {
  lcd.clear();

  // Escribir ATOM centrado, letra por letra
  lcd.setCursor(6, 0);
  const char nombre[] = "ATOM";
  for (int i = 0; i < 4; i++) {
    lcd.print(nombre[i]);
    delay(350);
  }
  delay(300);

  // Dibujar y llenar la barra centrada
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

void avisar(const char *txt) {
  strncpy(avisoTxt, txt, 16);
  avisoTxt[16] = '\0';
  avisoHasta = millis() + T_AVISO_MS;
  lcdFila(1, avisoTxt);
}

// Voltaje estimado a partir del tiempo de rampa (mas fino que el codigo de 4 bits)
float voltajeEstimado(const Lectura &l) {
  if (!l.cruzo) return 5.0f;
  if (T_FULL_US <= T_CERO_US || l.t <= T_CERO_US) return 0.0f;
  return 5.0f * (float)(l.t - T_CERO_US) / (float)(T_FULL_US - T_CERO_US);
}

void actualizarLcd() {
  char bits[5], fila[17];

  // Fila 0: lectura en vivo
  bitsATexto(ultima.codigo, bits);
  if (ultima.cruzo) {
    char volt[8];
    dtostrf(voltajeEstimado(ultima), 5, 2, volt);           // " 3.47"
    snprintf(fila, sizeof(fila), "ADC %s  %sV", bits, volt);
  } else {
    snprintf(fila, sizeof(fila), "ADC %s  >5.00V", bits);
  }
  lcdFila(0, fila);

  // Fila 1: barra de cambio de modo, aviso o estado normal
  uint32_t ahora = millis();
  if (botonEstable && ahora - tInicioPulsacion >= T_BARRA_MS) {
    uint32_t dt = ahora - tInicioPulsacion;
    if (dt >= T_CAMBIO_MODO_MS) {
      lcdFila(1, modo == MANUAL ? "Suelta -> AUTO" : "Suelta -> MANUAL");
    } else {
      lcd.setCursor(0, 1);
      lcd.print("Modo  ");
      int llenos = (int)(dt * 10 / T_CAMBIO_MODO_MS);
      for (int i = 0; i < 10; i++) {
        if (i < llenos) lcd.write(byte(0));
        else lcd.print('.');
      }
    }
  } else if ((int32_t)(avisoHasta - ahora) > 0) {
    lcdFila(1, avisoTxt);
  } else {
    bitsATexto(codigoEnviado, bits);
    snprintf(fila, sizeof(fila), "DAC %s  %6s", bits, modo == MANUAL ? "MANUAL" : "AUTO");
    lcdFila(1, fila);
  }
}

// ======================================================================
//  Salidas al DAC
// ======================================================================

void enviarAlDac(uint8_t codigo) {
  for (int i = 0; i < 4; i++) {
    digitalWrite(PIN_BITS[i], (codigo >> i) & 0x01);
  }
  codigoEnviado = codigo;
}

// ======================================================================
//  Conversion (ADC de rampa)
// ======================================================================

// Suelta la rampa y mide cuanto tarda en cruzar a Vsh.
uint32_t medirTiempoRampa(bool &cruzo) {
  digitalWrite(PIN_CTRL2, LOW);          // abre U10B: arranca la rampa
  uint32_t t0 = micros();

  while (true) {
    uint32_t t = micros() - t0;

    if (t > T_TIMEOUT_US) {              // nunca cruzo: entrada por encima del rango
      cruzo = false;
      return t;
    }

    if (digitalRead(PIN_COMP) == COMP_CRUZO) {
      // Confirmar que no es un pico de ruido en el cruce
      delayMicroseconds(3);
      if (digitalRead(PIN_COMP) == COMP_CRUZO) {
        cruzo = true;
        return t;
      }
    }
  }
}

uint8_t tiempoACodigo(uint32_t t, bool cruzo) {
  if (!cruzo) return 15;
  if (t <= T_CERO_US) return 0;
  if (T_FULL_US <= T_CERO_US) return 0;  // calibracion invalida

  uint32_t codigo = (uint64_t)(t - T_CERO_US) * 16 / (T_FULL_US - T_CERO_US);
  if (codigo > 15) codigo = 15;
  return (uint8_t)codigo;
}

// Hace una conversion completa. Al terminar deja el circuito muestreando
// otra vez (rampa en reset, U10A cerrado) hasta la siguiente.
Lectura convertir() {
  Lectura l;

  // Retencion
  digitalWrite(PIN_CTRL1, LOW);
  delayMicroseconds(T_ASENTAR_US);

  // Si con la rampa en 0 V el comparador ya marca cruce, la entrada esta en ~0 V
  if (digitalRead(PIN_COMP) == COMP_CRUZO) {
    l.t = 0;
    l.cruzo = true;
  } else {
    l.t = medirTiempoRampa(l.cruzo);
  }

  // Reset inmediato de la rampa y de vuelta a muestrear
  digitalWrite(PIN_CTRL2, HIGH);
  digitalWrite(PIN_CTRL1, HIGH);

  l.codigo = tiempoACodigo(l.t, l.cruzo);
  return l;
}

// ======================================================================
//  Boton CONVERTIR
// ======================================================================

void alPulsar() {
  if (modo == MANUAL) {
    enviarAlDac(ultima.codigo);
    char bits[5], txt[17];
    bitsATexto(codigoEnviado, bits);
    snprintf(txt, sizeof(txt), "DAC %s ENVIADO", bits);
    avisar(txt);
    Serial.print(">> Enviado al DAC: ");
    Serial.println(bits);
  }
}

void alSoltar(uint32_t duracion) {
  if (duracion < T_CAMBIO_MODO_MS) {
    // En AUTO una pulsacion corta no hace nada: recordar como volver a MANUAL
    if (modo == AUTO) avisar("AUTO (5s=MANUAL)");
    return;
  }

  modo = (modo == MANUAL) ? AUTO : MANUAL;
  if (modo == AUTO) {
    enviarAlDac(ultima.codigo);
    avisar("MODO: CONTINUO");
    Serial.println(">> Modo AUTO: se envia cada conversion");
  } else {
    avisar("MODO: AL PULSAR");
    Serial.println(">> Modo MANUAL: se envia al pulsar CONVERTIR");
  }
}

void revisarBoton() {
  uint32_t ahora = millis();
  bool crudo = (digitalRead(PIN_BOTON) == LOW);   // activo en bajo

  if (crudo != botonCrudoAnt) {
    botonCrudoAnt = crudo;
    tCambioCrudo = ahora;
  }
  if (crudo != botonEstable && ahora - tCambioCrudo >= T_REBOTE_MS) {
    botonEstable = crudo;
    if (botonEstable) {
      tInicioPulsacion = ahora;
      alPulsar();
    } else {
      alSoltar(ahora - tInicioPulsacion);
    }
    tUltimoLcd = 0;   // refrescar el LCD ya
  }
}

// ======================================================================
//  Monitor Serie
// ======================================================================

void guardarCalibracion() {
  prefs.putUInt("t0", T_CERO_US);
  prefs.putUInt("tf", T_FULL_US);
}

void imprimirAyuda() {
  Serial.print("Calibracion: T_CERO_US = ");
  Serial.print(T_CERO_US);
  Serial.print("  T_FULL_US = ");
  Serial.println(T_FULL_US);
  Serial.println("Comandos: '0' = cero (0 V)  '5' = fondo de escala (5 V)  'r' = valores teoricos  '?' = ayuda");
}

void revisarSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '0') {
      T_CERO_US = ultima.t;
      guardarCalibracion();
      Serial.print(">> T_CERO_US = ");
      Serial.println(T_CERO_US);
    } else if (c == '5') {
      T_FULL_US = ultima.t;
      guardarCalibracion();
      Serial.print(">> T_FULL_US = ");
      Serial.println(T_FULL_US);
    } else if (c == 'r') {
      T_CERO_US = T_CERO_DEF;
      T_FULL_US = T_FULL_DEF;
      guardarCalibracion();
      Serial.println(">> Calibracion teorica restaurada");
    } else if (c == '?') {
      imprimirAyuda();
    }
  }
}

void imprimirLectura(const Lectura &l) {
  char bits[5], env[5];
  bitsATexto(l.codigo, bits);
  bitsATexto(codigoEnviado, env);
  Serial.print("t = ");
  Serial.print(l.t);
  Serial.print(" us");
  if (!l.cruzo) Serial.print(" (sin cruce)");
  Serial.print("   codigo = ");
  if (l.codigo < 10) Serial.print(' ');
  Serial.print(l.codigo);
  Serial.print("   ABCD = ");
  Serial.print(bits);
  Serial.print("   ~");
  Serial.print(voltajeEstimado(l), 2);
  Serial.print(" V   DAC = ");
  Serial.print(env);
  Serial.println(modo == MANUAL ? "  [MANUAL]" : "  [AUTO]");
}

// ======================================================================

void setup() {
  Serial.begin(115200);

  pinMode(PIN_CTRL1, OUTPUT);
  pinMode(PIN_CTRL2, OUTPUT);
  pinMode(PIN_COMP, INPUT);              // GPIO34 es solo entrada, sin pull-up interno
  pinMode(PIN_BOTON, INPUT_PULLUP);
  for (int i = 0; i < 4; i++) pinMode(PIN_BITS[i], OUTPUT);
  enviarAlDac(0);

  digitalWrite(PIN_CTRL2, HIGH);         // rampa en reset
  digitalWrite(PIN_CTRL1, HIGH);         // muestreando

  prefs.begin("atom-adc", false);
  T_CERO_US = prefs.getUInt("t0", T_CERO_DEF);
  T_FULL_US = prefs.getUInt("tf", T_FULL_DEF);

  Wire.begin(PIN_SDA, PIN_SCL);
  lcd.init();
  lcd.backlight();
  lcd.createChar(0, bloque);
  animacionInicio();

  Serial.println();
  Serial.println("ATOM - ADC de rampa 4 bits listo. Modo MANUAL.");
  Serial.println("Pulsa CONVERTIR para enviar; mantenlo 5 s y suelta para cambiar de modo.");
  imprimirAyuda();

  tUltimaConv = millis();
}

void loop() {
  uint32_t ahora = millis();

  revisarSerial();
  revisarBoton();

  if (ahora - tUltimaConv >= PERIODO_CONV_MS) {
    tUltimaConv = ahora;
    ultima = convertir();
    if (modo == AUTO) enviarAlDac(ultima.codigo);
  }

  if (ahora - tUltimoSerie >= T_SERIE_MS) {
    tUltimoSerie = ahora;
    imprimirLectura(ultima);
  }

  if (ahora - tUltimoLcd >= T_LCD_MS) {
    tUltimoLcd = ahora;
    actualizarLcd();
  }
}
