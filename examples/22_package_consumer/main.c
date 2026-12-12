/* 22. Binary Package Consumer (C) — 설치된 kinetoryta_c 공유 라이브러리와 kinetoryta.h 만 쓴다. */
#include <kinetoryta/ffi/kinetoryta.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    kinetoryta_tween_desc d;
    kinetoryta_tween* t = NULL;
    float v[4] = {0};
    if (!kinetoryta_check_abi(KINETORYTA_C_ABI_VERSION)) {
        return 1;
    }
    memset(&d, 0, sizeof d);
    d.struct_size = sizeof d;
    d.components = 1;
    d.to[0] = 2.f;
    d.duration = 1.f;
    if (kinetoryta_tween_create(&d, &t) != KINETORYTA_OK) {
        return 1;
    }
    kinetoryta_tween_update(t, 0.5f, NULL);
    kinetoryta_tween_value(t, v);
    kinetoryta_tween_destroy(t);
    printf("Kinetoryta C ABI %s: linear tween at 0.5 = %.3f\n", kinetoryta_version_string(), v[0]);
    return (v[0] > 0.999f && v[0] < 1.001f) ? 0 : 1;
}
