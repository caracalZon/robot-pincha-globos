/*
 * ============================================================================
 *  ROBOT PINCHA-GLOBOS  -  Control por Bluetooth desde el celular
 *  Francisco Gabriel Perez Badillo
 * ----------------------------------------------------------------------------
 *  Hardware base:
 *    - Arduino UNO / Nano (ATmega328P)
 *    - Modulo Bluetooth HC-05 o HC-06 (Bluetooth clasico, SPP)
 *    - Driver de motores L298N (o L293D) con 2 motores DC
 *    - 1 servo SG90 con aguja/alfiler  -> mecanismo de estocada
 *    - Sensor ultrasonico HC-SR04 (opcional) -> ataque automatico
 *
 *  Protocolo: caracteres sueltos por puerto serie. Compatible con
 *  "Arduino Bluetooth Controller", "Bluetooth RC Car", "Serial Bluetooth
 *  Terminal" y el modulo Terminal de Dabble.
 *
 *    F = adelante      B = atras         L = izquierda    R = derecha
 *    G = adelante-izq  I = adelante-der  H = atras-izq    J = atras-der
 *    S = ALTO
 *    0..9 = velocidad (0 = quieto, 9 = maxima)   q = turbo (255)
 *    A = ESTOCADA (pinchar)
 *    T = activa/desactiva ataque automatico por sensor
 *    P = pide telemetria (distancia, velocidad, modo)
 * ============================================================================
 */

#include <SoftwareSerial.h>
#include <Servo.h>

/* ========================= 1. PINES ====================================== */
const uint8_t BT_RX = 10;   // Arduino pin 10 <- TX del HC-05
const uint8_t BT_TX = 11;   // Arduino pin 11 -> RX del HC-05 (CON DIVISOR!)

const uint8_t ENA = 5;      // PWM motor izquierdo
const uint8_t IN1 = 7;
const uint8_t IN2 = 8;

const uint8_t ENB = 6;      // PWM motor derecho
const uint8_t IN3 = 4;
const uint8_t IN4 = 12;

const uint8_t PIN_AGUJA = 9;   // servo de la aguja
const uint8_t TRIG      = A0;  // HC-SR04
const uint8_t ECHO      = A1;
const uint8_t LED_EST   = 13;  // LED de estado

/* OPCIONAL: pin STATE del HC-05 -> detecta desconexion real.
   Conectalo al pin 2 y descomenta la linea de abajo.                        */
// #define USAR_PIN_STATE 2

/* ========================= 2. AJUSTES =================================== */
// --- Mecanismo de la aguja (calibra estos dos angulos con tu servo) ---
const uint8_t ANG_REPOSO = 20;    // aguja recogida (protegida)
const uint8_t ANG_ATAQUE = 110;   // aguja extendida (pincha)
const uint16_t MS_EXTENDIDA    = 150;  // cuanto se queda afuera
const uint16_t MS_ENFRIAMIENTO = 250;  // pausa antes de poder repetir

// --- Motores ---
uint8_t velocidad      = 200;   // velocidad actual (0-255)
const uint8_t VEL_GIRO = 210;   // los giros necesitan mas fuerza
const uint8_t VEL_MIN_UTIL = 90; // abajo de esto el motor solo zumba
const int8_t TRIM_IZQ = 0;      // compensa si jala de un lado (-40 a 0)
const int8_t TRIM_DER = 0;

// --- Ataque automatico ---
bool autoAtaque = false;
const uint8_t DIST_DISPARO = 15;   // cm: a que distancia pincha solo

// --- Failsafe (seguridad: robot que no responde = robot que se escapa) ---
/* true  -> si no llega NINGUN comando en MS_FAILSAFE ms, frena solo.
            Usalo si tu app reenvia el comando mientras tienes el boton
            presionado (Dabble Gamepad, apps con "repeat/hold").
   false -> usalo si tu app manda la letra una sola vez al presionar
            y una 'S' al soltar (Bluetooth RC Car). */
const bool USAR_FAILSAFE   = true;
const uint16_t MS_FAILSAFE = 1200;

/* ========================= 3. ESTADO INTERNO ============================ */
SoftwareSerial BT(BT_RX, BT_TX);
Servo aguja;

enum EstadoAguja { LISTA, CLAVANDO, REGRESANDO };
EstadoAguja estadoAguja = LISTA;
unsigned long tAguja = 0;

unsigned long tUltimoComando = 0;
unsigned long tUltimaMedicion = 0;
unsigned long tParpadeo = 0;
bool enMovimiento = false;
uint16_t distancia = 999;

/* ========================= 4. MOTORES =================================== */
/* izq y der van de -255 (reversa a tope) a +255 (adelante a tope) */
void motores(int izq, int der) {
  izq = constrain(izq + (izq > 0 ? -TRIM_IZQ : TRIM_IZQ), -255, 255);
  der = constrain(der + (der > 0 ? -TRIM_DER : TRIM_DER), -255, 255);

  digitalWrite(IN1, izq >= 0);
  digitalWrite(IN2, izq <  0);
  digitalWrite(IN3, der >= 0);
  digitalWrite(IN4, der <  0);

  uint8_t pwmI = abs(izq), pwmD = abs(der);
  if (pwmI > 0 && pwmI < VEL_MIN_UTIL) pwmI = VEL_MIN_UTIL;
  if (pwmD > 0 && pwmD < VEL_MIN_UTIL) pwmD = VEL_MIN_UTIL;

  analogWrite(ENA, pwmI);
  analogWrite(ENB, pwmD);

  enMovimiento = (pwmI > 0 || pwmD > 0);
}

void frenar() {
  digitalWrite(IN1, LOW); digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW); digitalWrite(IN4, LOW);
  analogWrite(ENA, 0);    analogWrite(ENB, 0);
  enMovimiento = false;
}

/* ========================= 5. AGUJA (no bloqueante) ===================== */
void lanzarEstocada() {
  if (estadoAguja != LISTA) return;        // ya esta atacando
  aguja.write(ANG_ATAQUE);
  estadoAguja = CLAVANDO;
  tAguja = millis();
  digitalWrite(LED_EST, HIGH);
}

void actualizarAguja() {
  unsigned long ahora = millis();
  switch (estadoAguja) {
    case CLAVANDO:
      if (ahora - tAguja >= MS_EXTENDIDA) {
        aguja.write(ANG_REPOSO);
        estadoAguja = REGRESANDO;
        tAguja = ahora;
        digitalWrite(LED_EST, LOW);
      }
      break;
    case REGRESANDO:
      if (ahora - tAguja >= MS_ENFRIAMIENTO) estadoAguja = LISTA;
      break;
    case LISTA:
      break;
  }
}

/* ========================= 6. SENSOR ==================================== */
uint16_t medirDistancia() {
  digitalWrite(TRIG, LOW);  delayMicroseconds(2);
  digitalWrite(TRIG, HIGH); delayMicroseconds(10);
  digitalWrite(TRIG, LOW);
  unsigned long us = pulseIn(ECHO, HIGH, 20000UL);  // ~3.4 m de alcance
  if (us == 0) return 999;                          // sin eco
  return (uint16_t)(us / 58);                       // cm
}

/* ========================= 7. COMANDOS ================================== */
void ejecutar(char c) {
  tUltimoComando = millis();
  int v = velocidad;
  int lento = v / 3;                 // rueda interna en los diagonales

  switch (c) {
    case 'F': case 'f': motores( v,  v);        break;  // adelante
    case 'B': case 'b': motores(-v, -v);        break;  // atras
    case 'L': case 'l': motores(-VEL_GIRO,  VEL_GIRO); break;  // giro sobre eje
    case 'R': case 'r': motores( VEL_GIRO, -VEL_GIRO); break;
    case 'G': case 'g': motores(lento,  v);     break;  // adelante-izquierda
    case 'I': case 'i': motores( v, lento);     break;  // adelante-derecha
    case 'H': case 'h': motores(-lento, -v);    break;  // atras-izquierda
    case 'J': case 'j': motores(-v, -lento);    break;  // atras-derecha
    case 'S': case 's': frenar();               break;  // ALTO

    case 'A': case 'a': case 'W': case 'w':             // ESTOCADA
      lanzarEstocada();
      break;

    case 'T': case 't':                                 // auto-ataque on/off
      autoAtaque = !autoAtaque;
      BT.println(autoAtaque ? F("AUTO: ON") : F("AUTO: OFF"));
      break;

    case 'P': case 'p':                                 // telemetria
      BT.print(F("dist=")); BT.print(distancia);
      BT.print(F("cm vel=")); BT.print(velocidad);
      BT.print(F(" auto=")); BT.println(autoAtaque ? F("ON") : F("OFF"));
      break;

    case 'q': case 'Q': velocidad = 255; break;         // turbo

    default:
      if (c >= '0' && c <= '9') {                       // velocidad 0-9
        velocidad = map(c - '0', 0, 9, 0, 255);
        if (velocidad == 0) frenar();
      }
      break;
  }
}

/* ========================= 8. SETUP ===================================== */
void setup() {
  pinMode(ENA, OUTPUT); pinMode(IN1, OUTPUT); pinMode(IN2, OUTPUT);
  pinMode(ENB, OUTPUT); pinMode(IN3, OUTPUT); pinMode(IN4, OUTPUT);
  pinMode(TRIG, OUTPUT); pinMode(ECHO, INPUT);
  pinMode(LED_EST, OUTPUT);
#ifdef USAR_PIN_STATE
  pinMode(USAR_PIN_STATE, INPUT);
#endif

  frenar();

  aguja.attach(PIN_AGUJA);
  aguja.write(ANG_REPOSO);

  BT.begin(9600);          // baud por defecto del HC-05/HC-06
  Serial.begin(9600);      // monitor serie para depurar por USB
  BT.println(F("Robot listo. F B L R S | A=pinchar | T=auto | 0-9 vel"));

  // Arranque bloqueado 1.5 s: evita que salga disparado al encender
  delay(1500);
  tUltimoComando = millis();
}

/* ========================= 9. LOOP ===================================== */
void loop() {
  /* --- 9.1 Comandos que llegan del celular --- */
  while (BT.available()) ejecutar((char)BT.read());
  while (Serial.available()) ejecutar((char)Serial.read()); // pruebas por USB

  /* --- 9.2 Mecanismo de la aguja --- */
  actualizarAguja();

  /* --- 9.3 Sensor cada 60 ms --- */
  if (millis() - tUltimaMedicion >= 60) {
    tUltimaMedicion = millis();
    distancia = medirDistancia();

    if (autoAtaque && distancia <= DIST_DISPARO && estadoAguja == LISTA) {
      lanzarEstocada();
    }
  }

  /* --- 9.4 Failsafe: sin ordenes = frenar --- */
#ifdef USAR_PIN_STATE
  if (digitalRead(USAR_PIN_STATE) == LOW && enMovimiento) frenar();
#endif
  if (USAR_FAILSAFE && enMovimiento &&
      millis() - tUltimoComando > MS_FAILSAFE) {
    frenar();
    BT.println(F("FAILSAFE: sin senal, motores detenidos"));
  }

  /* --- 9.5 LED: parpadeo lento = listo, fijo = atacando --- */
  if (estadoAguja == LISTA && millis() - tParpadeo >= 700) {
    tParpadeo = millis();
    digitalWrite(LED_EST, !digitalRead(LED_EST));
  }
}
