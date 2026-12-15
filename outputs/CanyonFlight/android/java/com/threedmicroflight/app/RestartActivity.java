package com.threedmicroflight.app;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Process;

/**
 * Starts MainActivity again in a fresh process (it runs in its own ":restart" process).
 * The native game runs once per process, so when Android reuses a process whose game
 * already ended, MainActivity comes here: this kills the old process and launches anew.
 */
public final class RestartActivity extends Activity {
    static void restart(Activity from) {
        Intent i = new Intent(from, RestartActivity.class).putExtra("pid", Process.myPid());
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        from.startActivity(i);
        from.finish();
        Process.killProcess(Process.myPid());
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        int pid = getIntent().getIntExtra("pid", -1);
        if (pid > 0) Process.killProcess(pid);
        startActivity(new Intent(this, MainActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK));
        finish();
        Runtime.getRuntime().exit(0);
    }
}
