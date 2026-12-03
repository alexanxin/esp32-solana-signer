#pragma once
// Your profile picture for the Dashboard's Profile page: 80 x 80, already round. Made by
// scripts/make_avatar.py into src/icons/avatar.c, which is NOT in git. Without that file,
// profileAvatar() returns NULL (see avatar_none.c) and the page shows your first letter.
#include <lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

const lv_image_dsc_t* profileAvatar(void);

#ifdef __cplusplus
}
#endif
