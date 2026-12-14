Simulated microSD card for Wokwi (see wokwi.toml).

Wokwi copies this folder onto the card when the simulation starts, and copies
the card back here when it stops. Node A's CAN logs then appear in P914/:
LOGnnnnn.LOG (candump text, one line per CAN frame) and LOGnnnnn.TXT (which
boot the log is from). Delete P914/ to start with an empty card.
