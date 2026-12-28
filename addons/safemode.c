/* The web engine asks this library, which the stock image leaves out, whether the device wants web pages without the features that need new
 * machine code. iOS does not let an app make any, so the answer is yes: the engine then interprets scripts instead of compiling them. */
#include <stdint.h>

__attribute__((visibility("default")))
int32_t AdvancedSecurityModeGetStateByFeature(const char *feature, uint32_t feature_size, const char *about, uint32_t about_size, int32_t *on) {
    *on = 1;
    return 0;
}
