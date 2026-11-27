# Vehicle readings

Each app can read the signals below when its optional **Car data** permission is granted and the car supplies fresh values. An additional diagnostic source is available for vehicles with a reachable BMW ENET gateway and compatible DME or EGS readings. No gateway address ships with the apps.

| App | Manager Car data | Additional readings through the gateway |
| --- | --- | --- |
| Drive View | Road speed, engine RPM, oil temperature | Road speed, RPM, oil temperature, gauge boost calculated from charge and ambient pressure |
| Sprint Timer | Road speed | Road speed |
| Warm-up View | Oil temperature | Oil, coolant and transmission temperatures |
| Shift View | Engine RPM, road speed | Engine RPM, road speed |

Ethanol content is unavailable. Missing or stale samples leave the affected measurements unavailable. A source change, gap or overflow interrupts Sprint Timer's timing continuity.

## Enable optional gateway readings

1. Use the known ENET link-local IPv4 address of your own vehicle's gateway. On your phone, create a plain ASCII text file named `gateway-ip.txt` containing that address on one line. Omit port numbers and spaces. The accepted range is `169.254.1.0` through `169.254.254.255`.
2. Grant **Files** to the app in NBT Manager. From the paired phone, open the installed app's **Files** section, choose **Read files**, then **Add files**, and select the file. On iDrive you can also open the app's settings, choose **Files**, then **Import from a USB stick**, and select the file. Files belong to each app separately.
3. Close and reopen the app. It reads the file once at launch. A missing or invalid file keeps the diagnostic worker off. To turn it off later, remove the file under **Files** and relaunch. Car data continues to work independently when granted and available.

## Network use

When configured, only the visible app polls its selected gateway, using outgoing HSFZ over TCP port 6801. It also uses UDP port 42861 on the head unit's loopback address for short cooperative leases with other diagnostic readers. Only fixed diagnostic reads listed in `decoder.c` and HSFZ connection acknowledgements are sent. Health checks open neither socket. The app does not request inbound wireless firewall rules or MOST functions.

The gateway must be reachable from the head unit. Supported measurements and sampling rates depend on the vehicle. Road speed is stored in km/h and rendered in mph. Temperature is stored in °C and rendered in °F. The gauge boost calculation produces psi.

The diagnostic framing, signal conversions and cooperative lease are based on ID6Apps v0.7.6, commit `21004504ec92fe6dfb7b76c4a80a60195cdaf757`. See [the upstream licence](LICENSE-ID6Apps).

Run `python telemetry/tests/test_gateway.py` from the source root with a host C compiler named `cc`, or pass the compiler and its arguments after the script name.
