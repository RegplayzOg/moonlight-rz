import glob
import socket
import struct
import sys

HUB = sorted(glob.glob('/sys/devices/platform/vhci_hcd.0'))[0]


def ports():
    found = {}
    with open(HUB + '/status') as file:
        for line in file.read().splitlines()[1:]:
            parts = line.split()
            if len(parts) >= 7 and parts[0] == 'hs':
                found[int(parts[1])] = {'state': int(parts[2]), 'busid': parts[6]}
    return found


def whole(connection, size):
    data = b''
    while len(data) < size:
        piece = connection.recv(size - len(data))
        if not piece:
            raise SystemExit('attach: the other side closed')
        data += piece
    return data


def attach(address, port, busid, wanted):
    connection = socket.create_connection((address, port), 10)
    connection.settimeout(10)
    connection.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    connection.sendall(struct.pack('>HHI32s', 0x0111, 0x8003, 0, busid.encode()))
    version, code, status = struct.unpack('>HHI', whole(connection, 8))
    if (version, code, status) != (0x0111, 3, 0):
        raise SystemExit(f'attach: refused {version:x} {code:x} {status}')
    body = whole(connection, 312)
    bus, device, speed = struct.unpack('>III', body[288:300])
    connection.settimeout(None)
    with open(HUB + '/attach', 'w') as file:
        file.write(f'{wanted} {connection.fileno()} {bus << 16 | device} {speed}')
    print(f'attach: port {wanted}, speed {speed}')


def main():
    if sys.argv[1] == 'detach':
        with open(HUB + '/detach', 'w') as file:
            file.write(sys.argv[2])
    elif sys.argv[1] == 'state':
        print(ports().get(int(sys.argv[2]), {}).get('state', 0))
    elif sys.argv[1] == 'busid':
        print(ports().get(int(sys.argv[2]), {}).get('busid', ''))
    else:
        attach(sys.argv[1], int(sys.argv[2]), sys.argv[3], int(sys.argv[4]))


main()
