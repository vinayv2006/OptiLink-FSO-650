/*
 * =========================================================================
 *  OptiLink FSO-650 — RECEIVER (RX_Arduino.ino)
 *  Zero-RF Optical Laser Communication System (Verified AO Auto-Cal Build)
 * =========================================================================
 *
 *  FINAL RX WIRING (Arduino Uno R3 — NO shared ground with TX):
 *    - Blue LM393 Sensor VCC         ---> Arduino 5V
 *    - Blue LM393 Sensor GND         ---> Arduino GND
 *    - Blue LM393 Sensor AO          ---> Arduino A0  (Analog pin!)
 *    - Blue LM393 Sensor DO          ---> LEAVE EMPTY (Unused)
 *    - 5mm Green Status LED (+) Long ---> 220 ohm resistor ---> Pin D8
 *    - 5mm Green Status LED (-) Short---> Arduino GND
 *    - USB Cable                     ---> Laptop USB (9600 baud)
 *
 *  STARTUP CALIBRATION (2 SECONDS):
 *    1. Block the laser beam with your hand right when connecting RX (or click
 *       "Re-Calibrate RX" in the dashboard).
 *    2. Wait 2 seconds for dark level measurement, then uncover the beam so the
 *       red dot hits the black bulb from 3-5 cm away.
 *    3. Threshold auto-locks to the exact midpoint between Dark and Laser A0.
 *    4. Green LED (D8) lights solid for 2 seconds on every XOR-verified frame!
 * =========================================================================
 */

const int SENSOR_RX_PIN      = A0;     // Blue sensor AO -> A0 (DO unused)
const int RX_GREEN_LED       = 8;      // D8 -> 220 ohm -> Green Status LED (+)
const long USB_BAUD          = 9600;   // Must match Dashboard Web Serial (9600)
const unsigned long BIT_US   = 10000;  // 10 ms/bit (100 bps) — Must match TX_Arduino.ino

int darkVal   = 1000;
int lightVal  = 500;
int threshold = 750;
bool calibrated  = false;
bool beamBlocked = true;

unsigned long lastByteMs      = 0;
unsigned long lastStatusMs    = 0;
unsigned long lastHeartbeatMs = 0;

bool greenLedOn = false;
unsigned long greenLedStart = 0;

// --- Zero-RAM streaming frame verifier (triggers Green LED on D8 for any frame size) ---
enum FrameState { FS_IDLE, FS_PAYLOAD, FS_CHK1, FS_CHK2, FS_END };
FrameState fState = FS_IDLE;
char tagBuf[5] = {0, 0, 0, 0, 0};
byte tagLen = 0;
byte runningXor = 0;
byte recvChk = 0;

int hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

void triggerGreenLed() {
  digitalWrite(RX_GREEN_LED, HIGH);
  greenLedOn = true;
  greenLedStart = millis();
}

void resetFrameTracker() {
  fState = FS_IDLE;
  tagLen = 0;
  runningXor = 0;
  recvChk = 0;
}

void feedFrameTracker(char c) {
  if (fState == FS_IDLE) {
    if (tagLen < 5) {
      tagBuf[tagLen++] = c;
    } else {
      for (int i = 0; i < 4; i++) tagBuf[i] = tagBuf[i + 1];
      tagBuf[4] = c;
    }
    if (tagLen == 5 && tagBuf[0] == '<' && tagBuf[4] == '>') {
      if ((tagBuf[1] == 'T' && tagBuf[2] == 'X' && tagBuf[3] == 'T') ||
          (tagBuf[1] == 'A' && tagBuf[2] == 'U' && tagBuf[3] == 'D') ||
          (tagBuf[1] == 'I' && tagBuf[2] == 'M' && tagBuf[3] == 'G')) {
        fState = FS_PAYLOAD;
        tagLen = 0;
        runningXor = 0;
      }
    }
  } else if (fState == FS_PAYLOAD) {
    if (tagLen < 5) {
      tagBuf[tagLen++] = c;
    } else {
      runningXor ^= (byte)tagBuf[0];
      for (int i = 0; i < 4; i++) tagBuf[i] = tagBuf[i + 1];
      tagBuf[4] = c;
    }
    if (tagLen == 5 &&
        tagBuf[0] == '|' && tagBuf[1] == 'C' && tagBuf[2] == 'H' &&
        tagBuf[3] == 'K' && tagBuf[4] == ':') {
      fState = FS_CHK1;
      tagLen = 0;
    }
  } else if (fState == FS_CHK1) {
    int n = hexNibble(c);
    if (n >= 0) {
      recvChk = (byte)(n << 4);
      fState = FS_CHK2;
    } else {
      resetFrameTracker();
    }
  } else if (fState == FS_CHK2) {
    int n = hexNibble(c);
    if (n >= 0) {
      recvChk |= (byte)n;
      fState = FS_END;
      tagLen = 0;
    } else {
      resetFrameTracker();
    }
  } else if (fState == FS_END) {
    if (tagLen < 5) {
      tagBuf[tagLen++] = c;
    } else {
      for (int i = 0; i < 4; i++) tagBuf[i] = tagBuf[i + 1];
      tagBuf[4] = c;
    }
    if (tagLen == 5 &&
        tagBuf[0] == '<' && tagBuf[1] == 'E' && tagBuf[2] == 'N' &&
        tagBuf[3] == 'D' && tagBuf[4] == '>') {
      if (recvChk == runningXor) {
        triggerGreenLed();  // Verified XOR8 checksum -> Light Green LED for 2 seconds!
      }
      resetFrameTracker();
    } else if (tagLen >= 5) {
      resetFrameTracker();
    }
  }
}

inline bool isLaserOn() {
  // Blue LM393 photodiode module: AO is HIGH (~950-1023) in dark, drops LOWER when laser hits it
  return analogRead(SENSOR_RX_PIN) < threshold;
}

void startCalibration() {
  calibrated = false;
  beamBlocked = true;
  resetFrameTracker();

  Serial.print("<CAL:WAIT_DARK>\n");
  long sum = 0;
  for (int i = 0; i < 20; i++) {
    sum += analogRead(SENSOR_RX_PIN);
    delay(100);
  }
  darkVal = (int)(sum / 20);
  lastStatusMs = 0;
}

void setup() {
  pinMode(SENSOR_RX_PIN, INPUT);
  pinMode(RX_GREEN_LED, OUTPUT);
  digitalWrite(RX_GREEN_LED, LOW);

  Serial.begin(USB_BAUD);
  delay(150);
  startCalibration();
}

void loop() {
  // 1. Auto-turn off Green Status LED after 2 seconds (non-blocking)
  if (greenLedOn && (millis() - greenLedStart >= 2000)) {
    digitalWrite(RX_GREEN_LED, LOW);
    greenLedOn = false;
  }

  // 2. Dashboard commands ('R' = Re-calibrate RX, 'G' = test Green LED)
  while (Serial.available() > 0) {
    char cmd = (char)Serial.read();
    if (cmd == 'R' || cmd == 'r') {
      startCalibration();
      return;
    } else if (cmd == 'G' || cmd == 'g') {
      triggerGreenLed();
    }
  }

  // 3. Calibration & Beam-Lock Mode
  if (beamBlocked) {
    int val = analogRead(SENSOR_RX_PIN);

    // Auto-raise darkVal if beam was not blocked during the first 2 seconds
    if (!calibrated && val > darkVal + 15) {
      darkVal = val;
    }

    if (!calibrated) {
      if (darkVal - val >= 40) {
        delay(200);
        long sum = 0;
        for (int i = 0; i < 10; i++) {
          sum += analogRead(SENSOR_RX_PIN);
          delay(10);
        }
        int confirmVal = (int)(sum / 10);

        if (darkVal - confirmVal >= 40) {
          lightVal = confirmVal;
          threshold = (darkVal + lightVal) / 2;
          calibrated = true;
          beamBlocked = false;
          lastHeartbeatMs = millis();

          Serial.print("<CAL:LOCK:");
          Serial.print(darkVal);
          Serial.print(":");
          Serial.print(lightVal);
          Serial.print(":");
          Serial.print(threshold);
          Serial.print(">\n");
          Serial.print("<LINK:OK>\n");
        }
      } else if (millis() - lastStatusMs >= 1000) {
        lastStatusMs = millis();
        Serial.print("<CAL:AIM:");
        Serial.print(darkVal);
        Serial.print(":");
        Serial.print(val);
        Serial.print(">\n");
      }
    } else {
      // Already calibrated: wait for laser beam to return
      if (val < threshold) {
        delay(80);
        if (analogRead(SENSOR_RX_PIN) < threshold) {
          beamBlocked = false;
          resetFrameTracker();
          lastHeartbeatMs = millis();
          Serial.print("<LINK:OK>\n");
        }
      } else if (millis() - lastStatusMs >= 1500) {
        lastStatusMs = millis();
        Serial.print("<LINK:LOST:");
        Serial.print(val);
        Serial.print(">\n");
      }
    }
    return;
  }

  // 4. Detect Start bit (Laser turns OFF -> A0 rises >= threshold)
  if (!isLaserOn()) {
    unsigned long t0 = micros();

    // Sample center of Start bit (5 ms)
    while (micros() - t0 < (BIT_US / 2)) {}

    if (!isLaserOn()) {
      byte b = 0;

      // Sample 8 data bits LSB-first at exact center of each 10 ms slot
      for (int i = 0; i < 8; i++) {
        unsigned long target = (unsigned long)(i + 1) * BIT_US + (BIT_US / 2);
        while (micros() - t0 < target) {}
        if (isLaserOn()) {
          b |= (1 << i);
        }
      }

      // Sample center of Stop bit (95 ms)
      unsigned long stopTarget = 9UL * BIT_US + (BIT_US / 2);
      while (micros() - t0 < stopTarget) {}

      if (isLaserOn()) {
        char c = (char)b;
        if (c == '\n' || c == '\r' || (c >= 32 && c <= 126)) {
          Serial.write(b);          // Forward live to OptiLink Dashboard
          feedFrameTracker(c);      // Verify XOR8 in 5 bytes RAM for Green LED
          lastByteMs = millis();
          lastHeartbeatMs = millis();
        }
      } else {
        // Stop bit stayed dark -> confirm if beam is physically obstructed (> 350 ms)
        unsigned long blockStart = millis();
        while (!isLaserOn()) {
          if (millis() - blockStart > 350) {
            beamBlocked = true;
            resetFrameTracker();
            lastStatusMs = millis();
            Serial.print("\n<LINK:LOST:");
            Serial.print(analogRead(SENSOR_RX_PIN));
            Serial.print(">\n");
            break;
          }
        }
      }
    }
  }

  // 5. Periodic idle link heartbeat (ONLY when completely idle > 1.5s)
  if (millis() - lastByteMs > 1500 && millis() - lastHeartbeatMs > 2000) {
    lastHeartbeatMs = millis();
    Serial.print("<LINK:OK:");
    Serial.print(analogRead(SENSOR_RX_PIN));
    Serial.print(">\n");
  }
}
