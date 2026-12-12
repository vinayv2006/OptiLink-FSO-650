/*
 * =========================================================================
 *  OptiLink FSO-650 — TRANSMITTER (TX_Arduino.ino)
 *  Zero-RF Optical Laser Communication System (Verified Hardware Build)
 * =========================================================================
 *
 *  FINAL TX WIRING (Arduino Uno R3 — NO shared ground with RX):
 *    - 650nm Red Laser (+) Red wire  ---> 100 ohm resistor ---> Pin D7
 *    - 650nm Red Laser (-) Black/Blue---> Arduino GND
 *    - 5mm Red Status LED (+) Long   ---> 220 ohm resistor ---> Pin D8
 *    - 5mm Red Status LED (-) Short  ---> Arduino GND
 *    - USB Cable                     ---> Laptop USB (9600 baud)
 *
 *  OPTICAL SETTINGS:
 *    - BIT_US = 10000 (10 ms/bit = 100 bps OOK — verified on your hardware).
 *    - Idle state: Laser stays ON (HIGH) for continuous alignment & lock.
 *    - TX Red LED (D8): Glows solid while transmitting optical frames.
 * =========================================================================
 */

const int LASER_TX_PIN      = 7;      // D7 -> 100 ohm -> Laser Red (+)
const int TX_RED_LED        = 8;      // D8 -> 220 ohm -> Red Status LED (+)
const long USB_BAUD         = 9600;   // Must match Dashboard Web Serial (9600)
const unsigned int BIT_US   = 10000;  // 10 ms/bit (100 bps) — Must match RX_Arduino.ino

unsigned long lastTxMs = 0;
bool txLedActive = false;

void sendOpticalByte(byte b) {
  // Start bit: Laser OFF (LOW)
  digitalWrite(LASER_TX_PIN, LOW);
  delayMicroseconds(BIT_US);

  // 8 Data bits (LSB first): 1 = Laser ON (HIGH), 0 = Laser OFF (LOW)
  for (int i = 0; i < 8; i++) {
    digitalWrite(LASER_TX_PIN, ((b >> i) & 1) ? HIGH : LOW);
    delayMicroseconds(BIT_US);
  }

  // 2 Stop bits: Laser ON (HIGH = idle carrier)
  digitalWrite(LASER_TX_PIN, HIGH);
  delayMicroseconds(BIT_US);
  delayMicroseconds(BIT_US);
}

void setup() {
  pinMode(LASER_TX_PIN, OUTPUT);
  pinMode(TX_RED_LED, OUTPUT);

  digitalWrite(LASER_TX_PIN, HIGH);   // Keep laser ON while idle for aiming & link lock
  digitalWrite(TX_RED_LED, LOW);      // Red activity LED OFF until data arrives

  Serial.begin(USB_BAUD);
  Serial.println("<SYS:TX_READY:100BPS>");
}

void loop() {
  // Forward every byte received from the Offline Web Dashboard out through the laser
  while (Serial.available() > 0) {
    byte b = (byte)Serial.read();

    if (!txLedActive) {
      digitalWrite(TX_RED_LED, HIGH); // Red LED ON while transmitting
      txLedActive = true;
    }

    sendOpticalByte(b);
    lastTxMs = millis();
  }

  // Turn off Red LED cleanly once USB stream stays idle for 180 ms
  if (txLedActive && (millis() - lastTxMs >= 180)) {
    digitalWrite(TX_RED_LED, LOW);
    txLedActive = false;
  }
}
