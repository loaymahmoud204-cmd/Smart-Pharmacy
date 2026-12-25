# Smart Pharmacy

An Arduino-based system that checks medicine expiry dates and dispenses medicines from two drawers: a regular drawer and a password-protected drawer for controlled medicines.

**Try the simulation:** https://wokwi.com/projects/482875928785227777

## Features
- Receives orders through the Serial Monitor (up to 10 medicines per order)
- Checks each listed medicine's expiry date using a real-time clock, and blocks expired ones with an alarm
- Opens the regular drawer for regular medicines
- Requires the pharmacist's password for controlled medicines (3 attempts, 30-second timeout)
- Skips unknown medicines
- Shows status on an LCD and prints an order summary

## Components
- Arduino Uno
- 2 servo motors (drawers)
- 16x2 I2C LCD
- 4x4 keypad
- DS1307 real-time clock
- Buzzer, green LED, red LED

## How to Run
1. Open the simulation link and press Play.
2. Type an order in the Serial Monitor, for example:
   ```
   REQ,304,Panadol;Brufen;Morphine
   ```
   `304` is the room number, and medicines are separated by `;`.
3. When asked for the password, enter `1234` (demo password).

## Limitations
- Medicine lists, expiry dates and the password are hard-coded.
- A listed medicine with no stored expiry date is dispensed without an expiry check.
- 
