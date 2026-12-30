# To send to the secondary serial port (for the custom weather/time data)
stty -F /dev/serial0 9600 cs8 -cstopb -parenb raw
echo -n "70.3,21.3,$(date +%s)" > /dev/serial0

# To send to the primary serial port 
stty -F /dev/serial0 115200 cs8 -cstopb -parenb raw
echo -n "XXX" > /dev/serial0
