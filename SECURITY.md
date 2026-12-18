# Security policy

This project includes a car anti-theft feature (Node C). To keep it useful, some details are **deliberately not published**:
codes, passphrases, phone numbers, the wiring location of the relay in a real car, and signing keys.
Please don't post any of these in issues, pull requests, discussions or the wiki, even for your own car.

## Reporting a problem

If you think you have found a weakness (in the immobilizer, the SMS commands, the garage Wi-Fi or firmware updates, or the CAN bus):

1. **Don't open a public issue.** Use GitHub's private reporting instead: the **Security** tab of this repository, then **Report a vulnerability**.
2. Say what you found, how to reproduce it and which node it affects.
3. You'll get an answer as soon as the maintainer can, usually within a week. This is a hobby project run by one person, so there is no bug bounty and no guaranteed timeline.

## What is already known

- CAN has no authentication. That's why nothing received over CAN may cut ignition or fuel.
- SMS sender numbers can be faked. Remote commands need an allowed number, a passphrase and a confirmation reply.
- A thief with physical access and enough time can defeat any hobby immobilizer. It is meant to stop casual theft, not a determined one.

## Safe use

This is experimental hobby firmware. Don't rely on it for anything safety-critical, and keep the car's original gauges and wiring able to work on their own.
