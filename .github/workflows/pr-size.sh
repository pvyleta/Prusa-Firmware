#!/bin/sh
# Prints a table of what a change costs in flash and SRAM (used by pr-size.yml).
#
#   pr-size.sh <base dir> <pr dir> <build>=<label>...
#
# <dir>/<build> is a build directory with MK3S_MULTILANG in it. Run from the repository root.
set -eu

base_dir=$1
pr_dir=$2
shift 2

elf=build_gen/MK3S/MK3S_lang_base
avr_size=$(./utils/bootstrap.py --print-dependency-directory avr-gcc)/bin/avr-size
flash_max=$(sed -n 's/^prusa_einsy_rambo\.upload\.maximum_size=\([0-9]*\).*/\1/p' .dependencies/prusa3dboards-*/boards.txt | head -n1)
ram_max=8192

# "<flash> <sram>" of an ELF file; fails when avr-size does not give both
sizes()
{
    "$avr_size" --mcu=atmega2560 -C "$1" |
        awk '/^Program:/ { f = $2 } /^Data:/ { r = $2 } END { if (f == "" || r == "") exit 1; print f, r }'
}

echo "All values in bytes, Δ against the base."
echo
echo "| Build | ΔFlash | ΔSRAM | Used Flash | Used SRAM | Free Flash | Free SRAM |"
echo "| ----- | -----: | ----: | ---------: | --------: | ---------: | --------: |"
for arg in "$@"; do
    build=${arg%%=*}
    base=$(sizes "$base_dir/$build/$elf")
    pr=$(sizes "$pr_dir/$build/$elf")
    printf '| %s | %+d | %+d | %d | %d | %d | %d |\n' "${arg#*=}" \
        $((${pr% *} - ${base% *})) $((${pr#* } - ${base#* })) "${pr% *}" "${pr#* }" \
        $((flash_max - ${pr% *})) $((ram_max - ${pr#* }))
done
