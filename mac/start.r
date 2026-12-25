#include "Dialogs.r"
#include "Processes.r"
#include "Finder.r"

/* jump table with one entry: segment 1, offset 0; 256 bytes below A5 for the QuickDraw globals */
data 'CODE' (0) { $"00000028 00000100 00000008 00000020 0000 3F3C0001 A9F0" };
data 'CODE' (1) { $$read("code.bin") };
data 'PBNT' (128) { $$read("blob.bin") };

resource 'ALRT' (128) { {0, 0, 150, 400}, 128, { OK, visible, silent, OK, visible, silent, OK, visible, silent, OK, visible, silent }, centerMainScreen };
resource 'DITL' (128) { {
	{115, 300, 135, 385}, Button { enabled, "Start" };
	{115, 200, 135, 285}, Button { enabled, "Cancel" };
	{12, 70, 105, 388}, StaticText { disabled, "Start Windows NT from the card?\n\nAll programs will quit. Save your documents first and leave the card in its slot. To return to Mac OS, restart from within Windows NT." };
} };
resource 'ALRT' (129) { {0, 0, 110, 380}, 129, { OK, visible, sound1, OK, visible, sound1, OK, visible, sound1, OK, visible, sound1 }, centerMainScreen };
resource 'DITL' (129) { {
	{78, 285, 98, 365}, Button { enabled, "OK" };
	{12, 70, 70, 368}, StaticText { disabled, "This program only runs on the PowerBook 1400." };
} };
resource 'ALRT' (130) { {0, 0, 110, 380}, 130, { OK, visible, sound1, OK, visible, sound1, OK, visible, sound1, OK, visible, sound1 }, centerMainScreen };
resource 'DITL' (130) { {
	{78, 285, 98, 365}, Button { enabled, "OK" };
	{12, 70, 70, 368}, StaticText { disabled, "Windows NT cannot be started (error ^0). Nothing was changed." };
} };

resource 'SIZE' (-1) {
	reserved, acceptSuspendResumeEvents, reserved, canBackground, doesActivateOnFGSwitch, backgroundAndForeground,
	dontGetFrontClicks, ignoreChildDiedEvents, is32BitCompatible, isHighLevelEventAware, onlyLocalHLEvents,
	notStationeryAware, dontUseTextEditServices, reserved, reserved, reserved,
	600 * 1024, 500 * 1024
};
