#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
if [ ! -e build/lvgl/CMakeLists.txt ]; then
    git clone --depth 1 --branch v9.3.0 https://github.com/lvgl/lvgl.git build/lvgl
fi
test "$(git -C build/lvgl describe --tags --exact-match)" = v9.3.0
# Upgrade existing generated configurations as well as clean builds.
if [[ -f firmware/build/sdkconfig ]]; then
    sed -i -E "/^(# )?CONFIG_(PM_ENABLE|PM_PROFILING|PM_LIGHT_SLEEP_CALLBACKS|FREERTOS_USE_TICKLESS_IDLE|LV_USE_BIDI|LV_USE_ARABIC_PERSIAN_CHARS|MBEDTLS_(INTERNAL|EXTERNAL|DEFAULT|CUSTOM)_MEM_ALLOC|MBEDTLS_HARDWARE_MPI|MBEDTLS_ECP_FIXED_POINT_OPTIM)(=| )/d" firmware/build/sdkconfig
    printf "\nCONFIG_PM_ENABLE=y\nCONFIG_PM_PROFILING=y\nCONFIG_PM_LIGHT_SLEEP_CALLBACKS=y\nCONFIG_FREERTOS_USE_TICKLESS_IDLE=y\nCONFIG_LV_USE_BIDI=y\nCONFIG_LV_USE_ARABIC_PERSIAN_CHARS=y\nCONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y\nCONFIG_MBEDTLS_HARDWARE_MPI=n\nCONFIG_MBEDTLS_ECP_FIXED_POINT_OPTIM=y\n" >>firmware/build/sdkconfig
fi
docker run --rm --network none --user "$(id -u):$(id -g)" -e HOME=/tmp \
    -e IDF_COMPONENT_MANAGER=0 -v "$PWD:/project" -w /project/firmware \
    espressif/idf:v5.5.2 idf.py -D SDKCONFIG=/project/firmware/build/sdkconfig build
