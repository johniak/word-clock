#include "SerialHelper.h"

void initSerial()
{
#if USE_SERIAL
    Serial.begin(115200);
#endif
}
