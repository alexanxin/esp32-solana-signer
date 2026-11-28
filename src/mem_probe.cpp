#include "mem_probe.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>  // uxTaskGetStackHighWaterMark()

namespace {

// What Falcon-512 signing needs, from the reference code (falcon.h) and Nielsen et al.
// (SECRYPT 2025, Falcon on a LoRa ESP32):
//  - one scratch buffer of 78 * 512 + 7 = 39,943 bytes for "sign_dyn" (signing without a
//    precomputed tree). It must be ONE piece, so we compare it with "biggest block".
//  - about 86 kB in total once the key, the signature and the stack are counted, so we
//    compare that with "lowest ever" (the worst moment, not a lucky one).
const uint32_t kFalconBlock = 39943;
const uint32_t kFalconTotal = 86 * 1024;

}  // namespace

void memProbe(const char* when) {
  uint32_t freeNow = ESP.getFreeHeap();
  uint32_t biggest = ESP.getMaxAllocHeap();
  uint32_t lowest = ESP.getMinFreeHeap();
  // FreeRTOS on ESP32 counts stack in bytes; NULL = the task calling us.
  uint32_t stackLeft = uxTaskGetStackHighWaterMark(nullptr);
  Serial.printf("[%6lu ms] MEM %s: free %u, biggest block %u, lowest ever %u, loop stack left %u\n",
                millis(), when, (unsigned)freeNow, (unsigned)biggest, (unsigned)lowest,
                (unsigned)stackLeft);

  bool blockOk = biggest >= kFalconBlock;
  bool totalOk = lowest >= kFalconTotal;
  Serial.printf("[%6lu ms] MEM   Falcon-512: scratch block %s (need %u), total %s (need %u) -> %s\n",
                millis(), blockOk ? "fits" : "TOO BIG", (unsigned)kFalconBlock,
                totalOk ? "fits" : "short", (unsigned)kFalconTotal,
                blockOk && totalOk ? "FITS"
                : blockOk          ? "MAYBE (only if signing frees other memory first)"
                                   : "DOES NOT FIT");
}
