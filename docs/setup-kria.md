# Prepare a KV260 for Bonsai

If your KV260 already boots the project Ubuntu image, start at **Verify the DDR reservation**. The same boot-time reservation serves BitNet and Bonsai.

## Boot and connect

On the **PC**, write the board-specific Kria Ubuntu 22.04 image to the intended microSD card using Raspberry Pi Imager and let verification finish. Writing the image erases the selected card. Insert the card with the KV260 powered off, connect Ethernet to a DHCP network, then power up. The starter kit boots QSPI firmware before loading Ubuntu from the SD card. For a blank display, use the J4 USB-UART console at 115200 8N1. For an older kit that cannot boot the image, check the K26 firmware compatibility guidance before changing QSPI. [AMD SD-card instructions](https://xilinx.github.io/kria-apps-docs/kv260/2022.1/linux_boot/ubuntu_22_04/build/html/docs/sdcard.html) · [UART instructions](https://xilinx.github.io/kria-apps-docs/kv260/2022.1/linux_boot/ubuntu_22_04/build/html/docs/uart.html) · [K26 boot firmware](https://xilinx-wiki.atlassian.net/wiki/pages/viewpage.action?pageId=2322497541)

On the **board console**, complete first login and set your own password. Install the runtime and device-tree utilities and check the Kria image's FPGA manager.

```bash
sudo apt update
sudo apt install openssh-server avahi-daemon rsync psmisc device-tree-compiler python3
sudo systemctl enable --now ssh avahi-daemon
hostname
ip -brief address
sudo xmutil bootfw_status
sudo xmutil listapps
```

The checked board reported Ubuntu 22.04.4 and kernel `5.15.0-1027-xilinx-zynqmp`. To use the hostname in the examples on a fresh board, run `sudo hostnamectl set-hostname kria` on its console.

On the **PC**, use the board's hostname or the DHCP address shown on its console. The examples use `ubuntu@kria.local`. For a direct laptop-to-board cable, see the [SSH skill](../.agents/skills/ssh-kria/SKILL.md).

## Verify the DDR reservation

Run from the **PC clone root** to copy the reservation helper and its configuration.

```bash
board=ubuntu@kria.local
ssh "$board" 'mkdir -p ~/bonsai-setup/tools ~/bonsai-setup/boards/kv260'
scp tools/board_memory.py "$board:bonsai-setup/tools/"
scp boards/kv260/memory.json "$board:bonsai-setup/boards/kv260/"
ssh -t "$board" 'cd ~/bonsai-setup && sudo python3 tools/board_memory.py verify'
```

A `PASS` means the live device tree marks the upper 2 GiB at `[0x800000000, 0x880000000)` as `no-map` and Linux excludes it from System RAM. Go directly to [deployment](setup-runtime.md). The node name `bitnet@800000000` is intentional and is checked by the Bonsai runner.

## Install the reservation on a fresh board

If verification reports the node is missing, run the following on the **board**. The helper targets the KV260 revB FIT configuration in the checked-in memory map. It builds from the installed FIT, checks for overlapping reservations and validates the generated tree. If your boot partition already has a custom `user-override.dtb`, review its changes first. Installing this generated override selects a tree derived from the FIT and backs up the previous override.

```bash
cd ~/bonsai-setup
python3 tools/board_memory.py build
sudo python3 tools/board_memory.py install
sudo reboot
```

Reconnect after reboot and run `sudo python3 ~/bonsai-setup/tools/board_memory.py verify`. Resolve a rejected FIT, memory map or boot script before deploying. To restore the override saved by this helper, run `sudo python3 ~/bonsai-setup/tools/board_memory.py rollback` and reboot. Restoring the prior override can remove the reservation Bonsai needs.

The helper uses the same DT transformation as the [BitNet KV260 reservation tool](https://github.com/kyleStadler1/fpga_transformer/blob/6e140c56dc18e7a29db3e4d75ff108026657ae1c/tools/board_memory.py).
