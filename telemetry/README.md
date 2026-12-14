# Vehicle readings

Grant Car data and Diagnostics independently in NBT Manager.

| App | Manager Car data | Additional readings through the gateway |
| --- | --- | --- |
| Drive View | Road speed, engine RPM, oil temperature | Road speed, RPM, oil temperature, gauge boost calculated from charge and ambient pressure |
| Sprint Timer | Road speed | Road speed |
| Warm-up View | Oil temperature | Oil, coolant and transmission temperatures |
| Shift View | Engine RPM, road speed | Engine RPM, road speed |

Ethanol content is unavailable. Missing or stale samples leave the affected measurements unavailable. A source change, gap or overflow interrupts Sprint Timer's timing continuity.

When a previously seen car-data topic disappears and returns, or its sequence
counter rolls back, its first value becomes a baseline. The reader waits for a
subsequent update before treating that topic as fresh. A cached zero-speed file
therefore cannot re-arm Sprint Timer on reconnect. Other topics continue to update.

## Diagnostic permissions

NBT Manager 0.9.0 supplies bridge 1.12. Each app requests engine reads
(12:read). Warm-up View also requests transmission reads (18:read).
The worker submits only the fixed queries in decoder.c. Manager owns the
connection and arbitrates access. Launching without Diagnostics leaves the
independent Car data source available. A package health check runs offline.

Supported signals and sampling rates depend on the vehicle. The diagnostic
signal conversions derive from ID6Apps v0.7.6. See [its licence](LICENSE-ID6Apps).
