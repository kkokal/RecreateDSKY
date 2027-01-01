# Manual test commands for the display arduino, over USB serial.
# Stop the router first: sudo systemctl stop kjkdsky
# The display arduino may be on ttyACM0 or ttyACM1. send_serial.py finds it automatically.
PORT=${1:-/dev/ttyACM0}
stty -F "$PORT" 115200 cs8 -cstopb -parenb raw

# t = test hardware
echo -n "t" > "$PORT"
sleep 8

# A sample 38-byte display frame: all lamps off, PROG 88, VERB 01, NOUN 02, temperatures and time
echo -n "0000000000000088""0102""+00703""+00213"" 01234" > "$PORT"
