package org.interinit.simonulator;

import android.content.Context;
import android.provider.Settings;
import java.io.File;
import java.util.List;

final class SimonSession {
    private static native void setBootId(int value);

    static void prepare(Context context, List<String> arguments) {
        setBootId(Settings.Global.getInt(context.getContentResolver(), Settings.Global.BOOT_COUNT, -1));
        SimonCaseHardware.restoreCard(context, arguments);
        File state = new File(context.getFilesDir(), "sta/ibmsimon/android-sleep.sta");
        if (state.isFile()) {
            arguments.add("-state");
            arguments.add("android-sleep");
        }
    }
}
