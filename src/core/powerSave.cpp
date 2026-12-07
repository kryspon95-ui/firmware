#include "powerSave.h"
#include "display.h"
#include "settings.h"

/* Check if it's time to put the device to sleep */
#define SCREEN_OFF_DELAY 5000

// Idle CPU throttle steps. Both stay >= 80 MHz, the minimum the Wi-Fi/BT modem
// needs, so an idle session that still has a radio up (e.g. the WebUI) is safe.
// 160 MHz keeps the UI fully responsive while the screen is only dimmed; 80 MHz
// is applied once the screen is off and the device is about to be untouched.
#define POWERSAVE_DIM_CPU_MHZ 160
#define POWERSAVE_OFF_CPU_MHZ 80

// Change the CPU clock only when it differs from the target. setCpuFrequencyMhz()
// reconfigures the UART divider and APB clock on every call, so skipping no-op
// calls avoids needless peripheral churn when checkPowerSaveTime() polls often.
static void setCpuMhzIfNeeded(uint32_t mhz) {
    if (getCpuFrequencyMhz() != mhz) setCpuFrequencyMhz(mhz);
}

// Return to the full default clock after an idle throttle. No-op when already there.
static void restorePerformance() { setCpuMhzIfNeeded(CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ); }

void fadeOutScreen(int startValue) {
    for (int brightValue = startValue; brightValue >= 0; brightValue -= 1) {
        setBrightness(max(brightValue, 0), false);
        delay(5);
    }
    turnOffDisplay();
}

void checkPowerSaveTime() {
    // Power save disabled: make sure we never leave the CPU throttled.
    if (bruceConfig.dimmerSet == 0) {
        restorePerformance();
        return;
    }

    unsigned long elapsed = millis() - previousMillis;
    int startDimmerBright = bruceConfig.bright / 3;
    int dimmerSetMs = bruceConfig.dimmerSet * 1000;

    // TEMP DEBUG (dimmer diagnosis): prints the idle countdown to Serial every ~2s.
    // If "elapsed" keeps climbing past "set" -> the screen should dim/off; if it
    // keeps resetting to ~0 while untouched -> something is resetting previousMillis.
    // Remove this block once the dimmer is confirmed working.
    static unsigned long _dimDbg = 0;
    if (millis() - _dimDbg > 2000) {
        _dimDbg = millis();
        Serial.printf(
            "[DIM] elapsed=%lu set=%d dimmer=%d off=%d sleep=%d\n", elapsed, dimmerSetMs, (int)dimmer,
            (int)isScreenOff, (int)isSleeping
        );
    }

    if (elapsed < dimmerSetMs) {
        // Recent activity (previousMillis was just reset, e.g. by a wake/key press):
        // ensure we are back at full speed. This replaces touching wakeUpScreen().
        restorePerformance();
    } else if (elapsed >= dimmerSetMs && !dimmer && !isSleeping) {
        dimmer = true;
        setBrightness(startDimmerBright, false);
        setCpuMhzIfNeeded(POWERSAVE_DIM_CPU_MHZ); // first idle step: ease off the clock
    } else if (elapsed >= (dimmerSetMs + SCREEN_OFF_DELAY) && !isScreenOff && !isSleeping) {
        isScreenOff = true;
        fadeOutScreen(startDimmerBright);
        setCpuMhzIfNeeded(POWERSAVE_OFF_CPU_MHZ); // screen is dark: drop to the floor
    }
}

void sleepModeOn() {
    isSleeping = true;
    setCpuFrequencyMhz(80);

    int startDimmerBright = bruceConfig.bright / 3;

    fadeOutScreen(startDimmerBright);

    panelSleep(true); //  power down screen

    disableCore0WDT();
#if SOC_CPU_CORES_NUM > 1
    disableCore1WDT();
#endif
    disableLoopWDT();
    delay(200);
}

void sleepModeOff() {
    isSleeping = false;
    setCpuFrequencyMhz(CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ);

    panelSleep(false); // wake the screen back up

    getBrightness();
    enableCore0WDT();
#if SOC_CPU_CORES_NUM > 1
    enableCore1WDT();
#endif
    enableLoopWDT();
    feedLoopWDT();
    delay(200);
}
