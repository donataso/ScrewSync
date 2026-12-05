#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include "Console.hpp"
#include "PersistBlob.hpp"
#include "Settings.hpp"
#include "Pins.hpp"
#include "InputSampler.hpp"
#include "Encoder.hpp"
#include "Handwheel.hpp"
#include "Stepper.hpp"
#include "RunSettings.hpp"
#include "Machine.hpp"
#include "Watchdog.hpp"
#include "Mode.hpp"
#include "ProbeInput.hpp"
#include "EstopInput.hpp"
#include "HomeInput.hpp"
#include "Homing.hpp"
#include "Wcs.hpp"
#include "ThreadStore.hpp"
#include "Jog.hpp"
#include "Rpm.hpp"
#include "Wifi.hpp"
#include "WebUi.hpp"
#include "Display.hpp"
#include "Switches.hpp"
#include "Outputs.hpp"
#include "Pendant.hpp"

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF); // Wifi declares against this module

int main(void)
{
    PersistBlob::preload();
    Machine::begin();
    Settings::load();
    Pins::begin();
    InputSampler::begin();
    Outputs::begin();
    Encoder::begin();
    Handwheel::begin();
    Stepper::begin();
    ProbeInput::begin(Mode::probeEdge);
    HomeInput::begin(Homing::onEdge);
    Wcs::begin();
    Homing::refreshGate();
    EstopInput::begin();
    Watchdog::begin();
    RunSettings::load();
    ThreadStore::begin();
    Mode::begin();
    Machine::applyBootState();
    Jog::begin();
    Switches::begin();
    Pendant::begin();
    Rpm::begin();
    Display::begin();
    Wifi::begin();
    WebUi::begin();

    while (1) {
        consolePoll();
        Wifi::loop();
        WebUi::poll();
        k_sleep(K_MSEC(50));
    }
}
