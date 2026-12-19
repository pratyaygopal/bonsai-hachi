#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
original_args=("$@")
usage() { echo 'Usage: bash demo.sh [banked] [probe|demo|bench|chatbot [max-output-tokens]]'; }
banked=false
if [[ ${1:-} == banked ]]; then banked=true; shift; fi
mode=${1:-demo}
case $mode in
    chatbot)
        limit=${2:-32}
        if (( $# > 2 )) || { [[ $limit != max ]] && { [[ ! $limit =~ ^[1-9][0-9]{0,4}$ ]] || (( limit > 32768 )); }; }; then
            echo 'Use chatbot with a reply limit of 1–32768 tokens or max.' >&2
            exit 2
        fi ;;
    demo|probe|bench) (( $# <= 1 )) || { usage >&2; exit 2; } ;;
    --help|-h) usage; exit 0 ;;
    *) usage >&2; exit 2 ;;
esac

if [[ ! -f small/u55c/hft_demo.py ]]; then
    # A standalone copy needs the matching Bonsai host, layout and user image.
    rev=62548ba21ab26382c554f84b1647032212f4b6cc
    cache=build/hft03-demo
    checkout="$PWD/$cache/$rev"
    mkdir -p "$cache"
    (
        flock 9
        if [[ ! -d $checkout ]]; then
            tmp=$(mktemp -d "$cache/checkout.XXXXXXXX")
            trap 'rm -rf -- "$tmp"' EXIT
            git -C "$tmp" init -q
            git -C "$tmp" fetch -q --depth 1 https://github.com/pratyaygopal/bonsai-hachi.git "$rev"
            GIT_LFS_SKIP_SMUDGE=1 git -C "$tmp" checkout -q --detach "$rev"
            mv -- "$tmp" "$checkout"
        fi
    ) 9>"$cache/checkout.lock"
    if [[ -n ${BONSAI_MODEL:-} || -f build/small/weights.bin ]]; then
        export BONSAI_MODEL="$(realpath -m -- "${BONSAI_MODEL:-build/small/weights.bin}")"
    fi
    if [[ $mode != probe && $mode != chatbot && $banked == false ]]; then
        bash "$checkout/prepare-model.sh"
    fi
    exec bash "$checkout/demo.sh" "${original_args[@]}"
fi

bdf=${BONSAI_HFT_BDF:-0000:83:00.1}
export XILINX_XRT=${XILINX_XRT:-/opt/xilinx/xrt}
export LD_LIBRARY_PATH="$XILINX_XRT/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
python=${PYTHON:-python3}
image=artifacts/u55c/bonsai_hbm.xclbin
model=${BONSAI_MODEL:-build/small/weights.bin}
receipt=small/u55c/model.sha256
cache=build/u55c
mkdir -p "$cache"
work=$(mktemp -d "$cache/demo.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT

if [[ ! -f $image ]]; then
    image="$work/bonsai_hbm.xclbin"
    curl -fLsS --retry 3 --connect-timeout 15 https://raw.githubusercontent.com/pratyaygopal/bonsai-hachi/0cff54fe5c194c5bc5df27769d6b4c7afdd636c3/artifacts/u55c/bonsai_hbm.xclbin -o "$image"
fi
image_receipt="$PWD/artifacts/u55c/bonsai_hbm.xclbin.sha256"
(cd "$(dirname "$image")" && sha256sum -c "$image_receipt")
if [[ $mode != probe ]]; then
    if $banked || [[ $mode == chatbot ]]; then
        ./prepare-model.sh banked
        export BONSAI_BANK_DIR="$PWD/build/small/banked4"
    else
        unset BONSAI_BANK_DIR
    fi
    if [[ ! -r $model ]]; then
        echo "Model missing: $model. Run bash prepare-model.sh or set BONSAI_MODEL." >&2
        exit 1
    fi
    printf '%s  %s\n' "$(awk '$2=="weights.bin"{print $1}' "$receipt")" "$model" | sha256sum -c
    printf '%s  %s\n' "$(awk '$2=="layout.h"{print $1}' "$receipt")" small/u55c/layout/layout.h | sha256sum -c
fi

interface=/sys/bus/pci/devices/$bdf/interface_uuids
if [[ ! -r $interface ]] || ! grep -Fxiq b7ac1abe1e3e1cb686d5a81232452676 "$interface"; then
    echo "Expected U55C shell interface unavailable at $bdf on $(hostname)." >&2
    exit 1
fi
flags=(-std=gnu++17 -O2 -I"$XILINX_XRT/include")
libs=(-L"$XILINX_XRT/lib" -lxrt_coreutil -pthread)
opts=()
if [[ $mode == probe ]]; then
    "${CXX:-g++}" "${flags[@]}" small/u55c/probe.cpp "${libs[@]}" -o "$work/probe"
    command=("$work/probe" "$bdf" "$image")
else
    "${CXX:-g++}" "${flags[@]}" -DBONSAI_U55C -DBONSAI_XRT -Ismall/u55c/layout \
        small/runner.cpp "${libs[@]}" -o "$work/runner"
    if [[ $mode == chatbot ]]; then
        ./small/u55c/chat-assets.sh
        chat_dir="$cache/chat-tokenizers-0.21.4"
        export PYTHONPATH="$PWD/$chat_dir/lib"
        opts=("$chat_dir/tokenizer.json" "$limit")
    fi
    export BONSAI_XRT_DEVICE="$bdf" BONSAI_VERIFY_UPLOAD=1
    command=("$python" -S small/u55c/hft_demo.py "$mode" "$image" "$model" "$work/runner" "${opts[@]}")
fi
echo "Loading Bonsai user image on $bdf"
"${command[@]}"
