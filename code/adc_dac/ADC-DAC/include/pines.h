#pragma once
// Pines del ESP32 DevKit V1 en la placa ADC (segun el esquematico).
// Compartido por el firmware principal y el contador de depuracion.

const int PIN_CTRL1 = 18;   // D18 -> ctrl1 -> U10A (muestreo)
const int PIN_CTRL2 = 19;   // D19 -> ctrl2 -> U10B (reset de la rampa)
const int PIN_COMP  = 34;   // D34 <- comp (divisor R38/R39, ~3.2 V en alto)
const int PIN_BOTON = 23;   // D23 <- SW1 "CONVERTIR" a GND (pull-up interno)
const int PIN_SDA   = 21;   // LCD (J1)
const int PIN_SCL   = 22;
const uint8_t LCD_ADDR = 0x27;

// Salidas al DAC, indexadas por peso: [0] = bit 0 (LSB) ... [3] = bit 3 (MSB)
// En el DAC (escalera R-2R) A es el MSB y D el LSB.
const int PIN_BITS[4] = {
  25,   // bit 0 (LSB) -> D -> D25 -> ADC_D
  26,   // bit 1       -> C -> D26 -> ADC_C
  27,   // bit 2       -> B -> D27 -> ADC_B
  14    // bit 3 (MSB) -> A -> D14 -> ADC_A
};
