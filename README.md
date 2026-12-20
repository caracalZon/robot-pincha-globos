# Robot pincha-globos — control por Bluetooth

Programa para Arduino de un robot de combate que se maneja desde el celular por
Bluetooth y revienta el globo del oponente con una aguja montada en un servo.

```
Arduino (C/C++) · HC-05/HC-06 · L298N · Servo SG90 · HC-SR04
```

---

## De dónde viene

En 2024 gané el **primer lugar en el torneo de robótica La Salle Tronix Oaxaca**,
en la categoría de batalla de robots: cada robot lleva un globo y gana el que
revienta el del contrario. El chasis y los componentes venían de un kit; lo mío
fue la programación del control de motores y de los sensores. Ese código se
perdió.

**Este repositorio es una reconstrucción, escrita en 2026.** No es el archivo
que corrió en el torneo. Reproduce la idea —un robot manejado a distancia que
ataca con una aguja— y agrega cosas que el original no tenía, como el
failsafe y la telemetría. El robot original usaba además un sensor infrarrojo;
esta versión trabaja solo con el ultrasónico.

---

## Cómo funciona

El celular manda una letra por Bluetooth y el robot la ejecuta. Funciona con
apps genéricas como *Arduino Bluetooth Controller*, *Bluetooth RC Car* o el
terminal de *Dabble*.

| Tecla | Acción |
| --- | --- |
| `F` `B` `L` `R` | Adelante, atrás, giro izquierda, giro derecha |
| `G` `I` `H` `J` | Diagonales (adelante-izq, adelante-der, atrás-izq, atrás-der) |
| `S` | Alto |
| `0`–`9` | Velocidad (0 detiene, 9 máxima) · `q` turbo |
| `A` | Estocada con la aguja |
| `T` | Activa o desactiva el ataque automático por sensor |
| `P` | Pide telemetría: distancia, velocidad y modo |

Con el ataque automático encendido, si el ultrasónico detecta algo a 15 cm o
menos, la aguja se dispara sola.

---

## Decisiones de diseño

**La aguja no usa `delay()`.** Extender y recoger la aguja tarda unos 400 ms.
Con un `delay()` el robot quedaría sordo a los comandos todo ese tiempo, justo
en el momento del ataque, cuando más importa poder esquivar. Por eso la aguja es
una máquina de estados (`LISTA → CLAVANDO → REGRESANDO`) que se revisa en cada
vuelta del `loop()` sin detenerlo.

**Failsafe: robot sin señal = robot que frena.** Si se cae el Bluetooth con el
robot avanzando, sin esto seguiría derecho hasta chocar o salirse del área. Si
pasan 1.2 s sin recibir comandos, los motores se detienen. Es configurable,
porque algunas apps mandan la letra una sola vez y otras la repiten mientras
mantienes el botón.

**Zona muerta de los motores.** Por debajo de cierto PWM un motor DC solo
zumba y no gira. `VEL_MIN_UTIL` sube cualquier valor bajo al mínimo útil, para
que una velocidad baja signifique "despacio" y no "nada".

**Compensación de lado.** Dos motores del mismo modelo casi nunca giran igual.
`TRIM_IZQ` y `TRIM_DER` corrigen el robot que se va chueco sin tocar la lógica.

**Arranque bloqueado 1.5 s.** Evita que salga disparado si al encenderlo le
llega basura por el puerto serie.

---

## Conexiones

| Componente | Pin del componente | Pin del Arduino |
| --- | --- | --- |
| HC-05 | TX | 10 |
| HC-05 | RX | 11 — **con divisor de voltaje**, el HC-05 trabaja a 3.3 V |
| L298N motor izquierdo | ENA · IN1 · IN2 | 5 · 7 · 8 |
| L298N motor derecho | ENB · IN3 · IN4 | 6 · 4 · 12 |
| Servo de la aguja | señal | 9 |
| HC-SR04 | TRIG · ECHO | A0 · A1 |
| LED de estado | — | 13 |
| HC-05 (opcional) | STATE | 2 |

Los ángulos de la aguja (`ANG_REPOSO`, `ANG_ATAQUE`) hay que calibrarlos con el
servo y el montaje reales.

---

## Limitaciones conocidas

- **`SoftwareSerial` y `Servo` juntos pueden hacer temblar la aguja.**
  `SoftwareSerial` apaga las interrupciones mientras recibe un carácter, y la
  librería `Servo` las necesita para generar sus pulsos a tiempo. Si el servo
  tiembla al mandar comandos, la solución es conectar el HC-05 al puerto serie
  de hardware (pines 0 y 1) o usar un Arduino con más de un puerto serie.
- **La medición de distancia bloquea hasta 20 ms** cada 60 ms (`pulseIn` con
  tope). Es aceptable para este uso, pero por eso la medición no se hace en
  cada vuelta del `loop()`.

---

## Cargarlo

1. Abre `robot_pincha_globos_bt/robot_pincha_globos_bt.ino` en el Arduino IDE.
2. Placa: Arduino UNO o Nano. Las librerías `Servo` y `SoftwareSerial` vienen
   incluidas.
3. Para probar sin robot, abre el Monitor Serie a 9600 baudios y escribe las
   letras: el programa acepta comandos por USB igual que por Bluetooth.

---

Francisco Gabriel Pérez Badillo — Oaxaca de Juárez
gp988860@gmail.com · [github.com/caracalZon](https://github.com/caracalZon)
