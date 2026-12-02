# ATOM — Módulo didáctico ADC–DAC de 4 bits

Equipo de laboratorio para ver, paso a paso, cómo una señal analógica se convierte en un número binario y cómo ese número vuelve a ser una señal analógica. Incluye esquemáticos y PCB en KiCad, simulaciones en LTspice, firmware para ESP32 y carcasa 3D.

![Equipo ATOM](docs/images/equipo_frontal.jpeg)
*Equipo ATOM terminado.*

### Video demostrativo: https://youtu.be/obGqeQkYhrg

### Integrantes:
Ángel Arzuaga, María Camila Castilla, Cristian Sepúlveda y Esteban Toro

## Descripción

ATOM está formado por dos placas:

- **Placa ADC**: toma una tensión de 0 a 5 V, la retiene con un circuito de muestreo y retención y la compara con una rampa. El ESP32 mide cuánto tarda la rampa en alcanzar la tensión retenida y convierte ese tiempo en un código de 4 bits (A = MSB … D = LSB). El código se muestra en LEDs y sale por un conector de 5 pines.
- **Placa DAC**: recibe esos 4 bits y los convierte de nuevo en tensión con una red de resistencias R-2R y un amplificador de salida. El resultado es una señal escalonada de 16 niveles.

Entre las dos placas se puede conectar un microcontrolador, una FPGA u otro dispositivo digital. Un selector permite elegir si las salidas digitales del ADC trabajan a 5 V o a 3.3 V.

La idea es que en clase se puedan comparar al mismo tiempo la tensión de entrada, su representación digital y la tensión reconstruida. Así se ven en la práctica la resolución, la cuantización, la codificación y el error de conversión.

| Característica | Valor |
|---|---|
| Resolución | 4 bits (16 códigos) |
| Rango de entrada | 0 a 5 V |
| Rango de salida | 0 a 5 V (medido: 0.04 a 4.99 V) |
| Escalón | 5 V / 16 = 0.3125 V |
| Nivel lógico de las salidas | 5 V o 3.3 V (selector) |
| Alimentación | Fuente de 12 V DC |

## Placas

![Placa ADC](docs/images/adc_vista_anotada.png)
*Placa ADC con sus elementos principales.*

![Placa DAC](docs/images/dac_vista_anotada.png)
*Placa DAC con sus elementos principales.*

Las placas son de una sola capa de cobre (cara inferior), pensadas para fabricarse con fresadora. Las conexiones de la cara superior se hacen con puentes de cable. Las guías de puentes están en `gerbers/`.

![Placas soldadas](docs/images/placas_soldadas.jpeg)
*Placas ADC (izquierda) y DAC (derecha) soldadas y montadas dentro de la carcasa.*

## Resultados

![Equipo en uso](docs/images/equipo_en_uso.jpeg)
*Equipo en funcionamiento: las placas se conectan con jumpers y la salida del DAC se mide con un multímetro.*

![Detalle del equipo en uso](docs/images/equipo_en_uso_detalle.jpeg)
*Los LEDs del ADC y del DAC muestran el mismo código (0111, n = 7); el multímetro marca 2.303 V, como en la tabla de rangos medidos.*

![Rampa del ADC](docs/images/osciloscopio_rampa.png)
*Rampa del ADC (canal 1) y tensión de entrada retenida (canal 2). La conversión termina cuando la rampa alcanza la entrada.*

![Escalera del DAC](docs/images/osciloscopio_escalera.png)
*Salida del DAC recorriendo los 16 códigos: la señal reconstruida avanza en escalones de unos 0.31 V.*

![Rangos de cuantización](docs/images/rangos_cuantizacion.jpeg)
*Rangos de tensión de entrada medidos para cada código y tensión de salida correspondiente.*

## Carcasa

![Carcasa](docs/images/carcasa_isometrica.png)
*Carcasa impresa en 3D. La tapa lleva las ventanas de las placas, los LEDs y los conectores.*

## Componentes utilizados

| Componente | Valor / Modelo | Placa | Datasheet |
|---|---|---|---|
| Microcontrolador | ESP32 DevKit V1 | ADC | [datasheet](https://www.espressif.com/sites/default/files/documentation/esp32_datasheet_en.pdf) |
| Amplificador operacional | LM358 | ADC (×3), DAC (×1) | [datasheet](https://www.ti.com/lit/ds/symlink/lm358.pdf) |
| Interruptor analógico | CD4066B | ADC | [datasheet](datasheets/CD4066B.pdf) |
| Inversor | 74LS04 | ADC, DAC | [datasheet](datasheets/74LS04.pdf) |
| Regulador de 5 V | L7805 | ADC | [datasheet](https://www.st.com/resource/en/datasheet/l78.pdf) |
| Transistor NPN | 2N3904 | ADC, DAC | [datasheet](datasheets/2N3904.pdf) |
| Transistor PNP | 2N3906 | ADC | [datasheet](datasheets/2N3906.pdf) |
| Pantalla | LCD 16×2 con módulo I2C | ADC | — |

La lista completa de componentes de cada placa está en [`docs/bom/`](docs/bom/).

## Estructura del repositorio

```
adc-dac-visual-lab/
├── kicad/
│   ├── adc/                  # Esquemático y PCB de la placa ADC (versión fabricada)
│   ├── dac/                  # Esquemático y PCB de la placa DAC (versión fabricada)
│   └── version_compacta/     # Variante más pequeña de las dos placas (no fabricada)
├── gerbers/
│   ├── adc/                  # Archivos para fresadora de la placa ADC (ver LEEME.txt)
│   └── dac/                  # Archivos para fresadora de la placa DAC (ver LEEME.txt)
├── code/adc_dac/ADC-DAC/     # Firmware del ESP32 (PlatformIO)
├── ltspice/                  # Simulaciones del ADC de rampa y del DAC R-2R
├── 3d/
│   ├── carcasa/              # Carcasa y tapa (STL para imprimir)
│   └── placas/               # Modelos 3D de las placas con componentes (STEP)
├── datasheets/               # Hojas de datos de los componentes y manual de usuario
├── docs/
│   ├── images/               # Fotos del equipo e imágenes usadas en este README
│   ├── esquematicos/         # Esquemáticos en PDF
│   └── bom/                  # Lista de componentes por placa (CSV)
└── LICENSE
```

## Cómo abrir los archivos

**KiCad** (versión 9.0 o superior):
1. Abre KiCad
2. File → Open Project → selecciona `kicad/adc/adc.kicad_pro` o `kicad/dac/dac.kicad_pro`

El símbolo y la huella del ESP32 DevKit V1 vienen de SnapEDA y ya están guardados dentro de los archivos del proyecto, así que no hace falta instalar ninguna librería para abrirlos.

**LTspice**:
1. Abre LTspice
2. File → Open → selecciona `ltspice/adc_rampa.asc` o `ltspice/dac_r2r_4bits.asc`
3. Ejecuta la simulación con Simulate → Run

`adc_rampa.asc` usa el amplificador operacional discreto `amp-op-bjt` (símbolo y subcircuito incluidos en la misma carpeta). `dac_r2r_4bits.asc` usa el modelo `lm358.mod`.

**Firmware** ([PlatformIO](https://platformio.org/)):
1. Abre la carpeta `code/adc_dac/ADC-DAC` en VS Code con la extensión PlatformIO
2. Conecta el ESP32 y sube el firmware principal:
   ```
   pio run -e esp32doit-devkit-v1 -t upload
   ```
3. Para probar solo la placa DAC hay un contador binario de 0 a 15:
   ```
   pio run -e contador -t upload
   ```

El firmware muestra la lectura en la pantalla LCD. En modo MANUAL envía el código al DAC cada vez que se pulsa CONVERTIR, y en modo AUTO lo envía en cada conversión; para cambiar de modo se mantiene pulsado el botón 5 s. La calibración se hace desde el Monitor Serie (115200 baudios): `0` con 0 V en la entrada, `5` con 5 V, `r` para volver a los valores teóricos y `?` para ver la ayuda.
## Licencia

Este proyecto está licenciado bajo **CERN-OHL-P v2**. Ver [LICENSE](LICENSE) para el texto completo.
