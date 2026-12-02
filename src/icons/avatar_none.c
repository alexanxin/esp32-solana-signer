// The stand-in when there is no src/icons/avatar.c: a "weak" function the linker uses only
// if nothing else defines profileAvatar(). Run scripts/make_avatar.py to add your picture.
#ifdef BLEND_CYD
#include "avatar.h"

__attribute__((weak)) const lv_image_dsc_t* profileAvatar(void) { return NULL; }
#endif
