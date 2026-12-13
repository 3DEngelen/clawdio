# The Device chooses the Displayed account; the Daemon always sends every Account

The **Daemon** puts every configured **Account** into each **Status payload**. Switching accounts happens on the **Device** by touch and needs no round trip, so swiping works while the Daemon is slow or unreachable. The choice is not persisted: the Device boots showing account 1. The Daemon therefore never knows or cares which Account is on screen, and anything that depends on the Displayed account (the mascot, sleep, the header strip) is decided in firmware.
