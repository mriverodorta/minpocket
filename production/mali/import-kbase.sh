#!/bin/sh
set -eu
src=$1
vendor=$2
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$src"
mkdir -p drivers/gpu/arm include/uapi/gpu/arm
cp -a "$vendor/drivers/gpu/arm/bifrost" drivers/gpu/arm/
cp -a "$vendor/include/uapi/gpu/arm/bifrost" include/uapi/gpu/arm/
grep -rhoE '^#[[:blank:]]*include [<"](linux|soc|trace)/[^>"]+' drivers/gpu/arm/bifrost |
    sed -E 's/^#[[:blank:]]*include [<"]//' | sort -u |
    while IFS= read -r header; do
        if [ ! -e "include/$header" ] && [ -e "$vendor/include/$header" ]; then
            mkdir -p "include/$(dirname "$header")"
            cp "$vendor/include/$header" "include/$header"
        fi
    done
printf '\nsource "drivers/gpu/arm/bifrost/Kconfig"\n' >> drivers/gpu/Kconfig
printf '\nobj-$(CONFIG_MALI_BIFROST) += arm/bifrost/\n' >> drivers/gpu/Makefile
python3 "$here/port-kbase.py" "$src"
