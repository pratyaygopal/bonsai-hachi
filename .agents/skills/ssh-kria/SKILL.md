---
name: ssh-kria
description: Connect to a Bonsai KV260 over SSH and diagnose mDNS, DHCP and direct Ethernet connectivity.
---

# Connect to the Kria

Use the destination the user supplied. For a board named `kria`, try `ssh -o ConnectTimeout=8 ubuntu@kria.local 'hostname && id -un'`. Accept a new host key after checking its fingerprint against the board console. Use the operator's configured key or an interactive password prompt.

For a direct cable, inspect the host network before changing it.

```bash
nmcli device status
nmcli connection show --active
getent ahostsv4 kria.local
ip -brief address
ip neighbor
```

Match the wired interface to the cable. If name discovery fails, obtain the board address from its console (`ip -brief address show eth0`) or the DHCP lease. Use `ip route get BOARD_IP` with that address to confirm the route uses Ethernet. A shared NetworkManager IPv4 profile on the host provides DHCP to the board. If setting up a new direct link, substitute the wired device from `nmcli device status` below and reuse an existing shared profile when available.

```bash
wired=YOUR_WIRED_INTERFACE
nmcli connection add type ethernet ifname "$wired" con-name kria-direct ipv4.method shared
nmcli connection up kria-direct
```

For repeated SSH, rsync and sudo operations, put the connection settings in a private host-side file. From the Bonsai repo root, the following example uses the ignored build directory and a short per-user control socket path.

```bash
mkdir -p build "$HOME/.ssh"
chmod 700 "$HOME/.ssh"
cat > build/kria-ssh.conf <<'CONFIG'
Host bonsai-board
    HostName kria.local
    User ubuntu
    ControlMaster auto
    ControlPersist 30m
    ControlPath ~/.ssh/bonsai-%C
CONFIG
export BONSAI_SSH_CONFIG="$PWD/build/kria-ssh.conf"
ssh -F "$BONSAI_SSH_CONFIG" bonsai-board hostname
ssh -F "$BONSAI_SSH_CONFIG" -O check bonsai-board
```

Use `bonsai-board` as the argument to `small/deploy.sh` or `demo.py --board` with that environment. If the address came from DHCP, set `HostName` to the verified address. An authentication error means SSH reached a server. A timeout calls for checking link state, address and routing. A changed host key calls for verifying the board's identity, especially after reimaging.
