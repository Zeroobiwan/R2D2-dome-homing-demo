#include <Arduino.h>
#include <QTRSensors.h>

namespace {

constexpr uint8_t POSITION_A_PIN = 0;
constexpr uint8_t POSITION_B_PIN = 1;
constexpr uint8_t HOME_BUTTON_PIN = 2;
constexpr uint8_t SYREN_TX_PIN = 23;
constexpr uint8_t SENSOR_COUNT = 2;
constexpr uint8_t POSITION_A_INDEX = 0;
constexpr uint8_t POSITION_B_INDEX = 1;
constexpr uint16_t QTR_TIMEOUT_US = 1000;
constexpr uint8_t SYREN_ADDRESS = 129;
constexpr uint32_t SYREN_BAUD = 9600;
constexpr int SYREN_MIN_POWER_PERCENT = 30;
constexpr int SYREN_MAX_POWER_PERCENT = 35;
constexpr int SYREN_HOMING_POWER_PERCENT = SYREN_MIN_POWER_PERCENT;
constexpr bool SYREN_DIRECTION_INVERTED = false;
constexpr bool QTR_ACTIVE_ON_DARK = true;
constexpr uint32_t HOME_BUTTON_DEBOUNCE_MS = 35;
constexpr uint32_t MOTOR_UPDATE_INTERVAL_MS = 50;
constexpr float POSITION_TOLERANCE_DEGREES = 4.0f;

// Keep this in sync with the encoder track: 8 signal periods per revolution.
constexpr int32_t COUNTS_PER_REVOLUTION = 32 * 4;
constexpr uint32_t REPORT_INTERVAL_MS = 100;

// Index: (previous state << 2) | current state, with state = A:B.
// The positive direction is 00 -> 01 -> 11 -> 10 -> 00.
constexpr int8_t QUADRATURE_TRANSITIONS[16] = {
     0,  1, -1,  0,
    -1,  0,  0,  1,
     1,  0,  0, -1,
     0, -1,  1,  0
};

const uint8_t SENSOR_PINS[SENSOR_COUNT] = {
     POSITION_A_PIN,
     POSITION_B_PIN
};

struct SensorRange {
    uint16_t minimum;
    uint16_t maximum;
};

constexpr SensorRange BLACK_RANGES[SENSOR_COUNT] = {
    {500, 1000}, // Position A
    {500, 1000}  // Position B
};

constexpr SensorRange WHITE_RANGES[SENSOR_COUNT] = {
    {10, 300}, // Position A
    {10, 300}  // Position B
};

QTRSensors qtr;
uint16_t sensorValues[SENSOR_COUNT] = {};
bool sensorDarkState[SENSOR_COUNT] = {};
int32_t encoderCount = 0;
uint8_t previousEncoderState = 0;
bool homeButtonRawPressed = false;
bool homeButtonPressed = false;
uint32_t homeButtonLastChange = 0;
bool homed = false;
bool direction = true;
int targetAngle = 90;
uint32_t lastMotorUpdateMs = 0;
uint32_t domerotationpause = 0;
int lastMotorPower = 127;

bool sensorActive(uint8_t sensorIndex)
{
    const uint16_t value = sensorValues[sensorIndex];
    const SensorRange black = BLACK_RANGES[sensorIndex];
    const SensorRange white = WHITE_RANGES[sensorIndex];

    if (value >= black.minimum && value <= black.maximum) {
        sensorDarkState[sensorIndex] = true;
    } else if (value >= white.minimum && value <= white.maximum) {
        sensorDarkState[sensorIndex] = false;
    }

    return QTR_ACTIVE_ON_DARK
        ? sensorDarkState[sensorIndex]
        : !sensorDarkState[sensorIndex];
}

uint8_t readEncoderState()
{
     return (sensorActive(POSITION_A_INDEX) ? 0b10 : 0) |
            (sensorActive(POSITION_B_INDEX) ? 0b01 : 0);
}

void updateEncoderSensors()
{
     qtr.read(sensorValues);

     const uint8_t currentEncoderState = readEncoderState();
     const uint8_t transition =
         static_cast<uint8_t>((previousEncoderState << 2) |
                              currentEncoderState);
     encoderCount += QUADRATURE_TRANSITIONS[transition];
     previousEncoderState = currentEncoderState;
}

void updateHomeButton(uint32_t now)
{
    const bool rawPressed = digitalRead(HOME_BUTTON_PIN) == LOW;
    if (rawPressed != homeButtonRawPressed) {
        homeButtonRawPressed = rawPressed;
        homeButtonLastChange = now;
    }

    if (homeButtonPressed != homeButtonRawPressed &&
        now - homeButtonLastChange >= HOME_BUTTON_DEBOUNCE_MS) {
        homeButtonPressed = homeButtonRawPressed;
        if (homeButtonPressed) {
            encoderCount = 0;
            homed = true;
            Serial.println("Home-Taster gedrueckt; Winkel auf 0 gesetzt.");
        }
    }
}

int32_t wrapCount(int32_t count)
{
    int32_t wrapped = count % COUNTS_PER_REVOLUTION;
    if (wrapped < 0) {
        wrapped += COUNTS_PER_REVOLUTION;
    }
    return wrapped;
}

void sendSyrenPacket(uint8_t command, uint8_t value)
{
    Serial0.write(SYREN_ADDRESS);
    Serial0.write(command);
    Serial0.write(value);
    Serial0.write((SYREN_ADDRESS + command + value) & 0x7F);
}

void setSyrenMotor(int power)
{
    power = constrain(power, -126, 126);
    const uint8_t command = power < 0 ? 1 : 0;
    sendSyrenPacket(command, static_cast<uint8_t>(abs(power)));
}

void driveDome(bool direction, int targetAngle)
{
    int normalizedTarget = targetAngle % 360;
    if (normalizedTarget < 0) {
        normalizedTarget += 360;
    }

    const int32_t currentCount = wrapCount(encoderCount);
    const int32_t targetCount = static_cast<int32_t>(lroundf(
        normalizedTarget * COUNTS_PER_REVOLUTION / 360.0f));
    int32_t shortestErrorCounts = targetCount - currentCount;
    if (shortestErrorCounts > COUNTS_PER_REVOLUTION / 2) {
        shortestErrorCounts -= COUNTS_PER_REVOLUTION;
    } else if (shortestErrorCounts < -COUNTS_PER_REVOLUTION / 2) {
        shortestErrorCounts += COUNTS_PER_REVOLUTION;
    }

    int power = 0;
    const float shortestErrorDegrees =
        abs(shortestErrorCounts) * 360.0f / COUNTS_PER_REVOLUTION;
    if (shortestErrorDegrees > POSITION_TOLERANCE_DEGREES) {
        int32_t distanceCounts = direction
            ? targetCount - currentCount
            : currentCount - targetCount;
        if (distanceCounts < 0) {
            distanceCounts += COUNTS_PER_REVOLUTION;
        }

        const float distanceDegrees =
            distanceCounts * 360.0f / COUNTS_PER_REVOLUTION;
        const float speedScale = min(distanceDegrees, 45.0f) / 45.0f;
        const int speedPercent = SYREN_MIN_POWER_PERCENT +
            static_cast<int>(lroundf(
                (SYREN_MAX_POWER_PERCENT - SYREN_MIN_POWER_PERCENT) *
                speedScale));
        const int magnitude = static_cast<int>(
            lroundf(126.0f * speedPercent / 100.0f));
        const bool movePositive = direction != SYREN_DIRECTION_INVERTED;
        power = movePositive ? magnitude : -magnitude;
    }

    if (power != lastMotorPower || power != 0) {
        setSyrenMotor(power);
        lastMotorPower = power;
        if(power == 0){
            domerotationpause = millis();
        }
    }
}

void updateDomeMotor(uint32_t now)
{
    if (now - lastMotorUpdateMs < MOTOR_UPDATE_INTERVAL_MS) {
        return;
    }
    lastMotorUpdateMs = now;

    if (homed) {
        driveDome(direction, targetAngle);
        return;
    }

    const int homingPower = static_cast<int>(
        lroundf(126.0f * SYREN_HOMING_POWER_PERCENT / 100.0f));
    const int power = SYREN_DIRECTION_INVERTED ? -homingPower : homingPower;
    if (power != lastMotorPower || power != 0) {
        setSyrenMotor(power);
        lastMotorPower = power;
    }
}

} // namespace

void setup()
{
    Serial.begin(115200);

    qtr.setTypeRC();
    qtr.setSensorPins(SENSOR_PINS, SENSOR_COUNT);
    qtr.setTimeout(QTR_TIMEOUT_US);
    pinMode(HOME_BUTTON_PIN, INPUT_PULLUP);

    qtr.read(sensorValues);

    previousEncoderState = readEncoderState();
    homeButtonRawPressed = digitalRead(HOME_BUTTON_PIN) == LOW;
    homeButtonPressed = homeButtonRawPressed;
    homeButtonLastChange = millis();
    if (homeButtonPressed) {
        homed = true;
        encoderCount = 0;
    }

    Serial0.begin(SYREN_BAUD, SERIAL_8N1, -1, SYREN_TX_PIN);
    delay(1500);
    Serial0.write(0xAA);
    Serial0.flush();
    delay(500);
    sendSyrenPacket(14, 10);
    setSyrenMotor(0);
    lastMotorPower = 0;

    Serial.printf(
        "Dome-QTR-RC gestartet: Position A=GPIO%u, B=GPIO%u, "
        "Home-Taster=GPIO%u (INPUT_PULLUP), SyRen TX=GPIO%u "
        "(Adresse %u), Timeout=%u us.\n",
        POSITION_A_PIN, POSITION_B_PIN, HOME_BUTTON_PIN,
        SYREN_TX_PIN, SYREN_ADDRESS,
        QTR_TIMEOUT_US);
    Serial.printf(
        "Sollwinkel: %d Grad (Toleranz: +/- %.1f Grad, "
        "Richtung: %s).\n",
        targetAngle, POSITION_TOLERANCE_DEGREES,
        direction ? "positiv" : "negativ");
    Serial.printf(
        "Fest definierte Bereiche: A Schwarz=%u-%u us, Weiss=%u-%u us; "
        "B Schwarz=%u-%u us, Weiss=%u-%u us.\n",
        BLACK_RANGES[POSITION_A_INDEX].minimum,
        BLACK_RANGES[POSITION_A_INDEX].maximum,
        WHITE_RANGES[POSITION_A_INDEX].minimum,
        WHITE_RANGES[POSITION_A_INDEX].maximum,
        BLACK_RANGES[POSITION_B_INDEX].minimum,
        BLACK_RANGES[POSITION_B_INDEX].maximum,
        WHITE_RANGES[POSITION_B_INDEX].minimum,
        WHITE_RANGES[POSITION_B_INDEX].maximum);
    Serial.println("Home-Taster zwischen GPIO und GND anschliessen.");
}

void loop()
{
    updateEncoderSensors();

    static uint32_t lastReport = 0;
    const uint32_t now = millis();
    updateHomeButton(now);
    updateDomeMotor(now);

    if (now - lastReport >= REPORT_INTERVAL_MS) {
        lastReport = now;

        if (homed) {
            const int32_t angleCount = wrapCount(encoderCount);
            const float angleDegrees = 360.0f * angleCount / COUNTS_PER_REVOLUTION;

            Serial.printf(
                "QTR-RC [A=%u B=%u us] | Home-Taster: %s | "
                "Winkel: %.2f / %d Grad | SyRen: %d | Zaehler: %ld\n",
                sensorValues[POSITION_A_INDEX],
                sensorValues[POSITION_B_INDEX],
                homeButtonPressed ? "gedrueckt" : "frei",
                angleDegrees,
                targetAngle,
                lastMotorPower,
                static_cast<long>(encoderCount)
            );
            
        } else {
            Serial.printf(
                "QTR-RC [A=%u B=%u us] | Home-Taster: %s | "
                "Home nicht erkannt, Homing laeuft | SyRen: %d | "
                "Zaehler: %ld\n",
                sensorValues[POSITION_A_INDEX],
                sensorValues[POSITION_B_INDEX],
                homeButtonPressed ? "gedrueckt" : "frei",
                lastMotorPower,
                static_cast<long>(encoderCount)
            );
        }
    }

    if (homed == true && lastMotorPower == 0) {
         if (now - domerotationpause >= random(5000, 15000)) {
            domerotationpause = now;
            targetAngle = random(0, 360);
            direction = random(0, 2);
            Serial.printf("Neuer Zielwinkel: %d Grad\n", targetAngle);
        }
       
    }
   
}
