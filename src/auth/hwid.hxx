#pragma once

#include <string>

namespace loader::auth
{

std::string getVolumeSerial();
std::string getMachineGuid();
std::string getDeviceHwid();
bool isDebuggerDetected();

} // namespace loader::auth
