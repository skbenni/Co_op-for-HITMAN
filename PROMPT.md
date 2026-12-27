Install the co-op mod "Co_op for HITMAN" (called "HM Co-op" in the game) for HITMAN World of Assassination on this Windows PC. Work through the steps in order. Talk to me in my language, and at the end explain briefly what you did.

Source (use only this one):
- Project: https://github.com/skbenni/Co_op-for-HITMAN
- File: https://github.com/skbenni/Co_op-for-HITMAN/releases/download/v0.15.0-hm1/HM-Co-op-0.15.0-hm1.zip
- SHA-256: 0339845c949539906f759509563d3fad985241a8fbe95801e373d2355bf27de1

Steps:
1. Check whether HITMAN3.exe is running. If it is, ask me to close the game and wait. Don't close it yourself.
2. Find the game folder. Steam: read the Steam path from the registry (HKCU\Software\Valve\Steam, value SteamPath) and all libraries from steamapps\libraryfolders.vdf, then look for steamapps\common\HITMAN 3\Retail\HITMAN3.exe. Epic: look in C:\ProgramData\Epic\EpicGamesLauncher\Data\Manifests. If you find nothing, ask me for the folder. The Game Pass version doesn't work: stop in that case.
3. Check the file version of HITMAN3.exe. It should be 3.300.1. If it is a different version, tell me and ask before you go on.
4. Download the ZIP file into a new, empty folder inside my Downloads folder and compare the SHA-256 checksum. If it doesn't match, stop at once and install nothing.
5. Unpack it there and read LIESMICH.txt (the instructions, in German).
6. Check whether the game's Retail folder already has mods.ini, dinput8.dll, ZHMModSDK.dll or a mods folder. If so, first back these files up into a folder called "HM-Co-op-Backup" next to the unpacked folder. An older version was called "Story-Koop" and has the same file mods\HitmanCoop.dll: you may replace that one after the backup. If there are other mods, name them and ask me before you overwrite anything.
7. Copy the CONTENTS of the unpacked "Retail" folder into the game's Retail folder. If there was already a mods.ini, don't replace it: only add the line [HitmanCoop] if it is missing.
8. Then compare every copied file with the original (except a mods.ini you added a line to).

Rules:
- Don't delete or change anything else, including saved games.
- Don't turn off antivirus, firewall or other protection, and don't add exceptions. If a file gets blocked, stop and tell me which one.
- If copying needs administrator rights, ask me first.
- Don't start the game yourself.

At the end, explain where the mod is, how to remove it, and how we play together (both start the same mission, press F2, one clicks "Host" and invites the other with "Invite", the other accepts).
