package com.pocketnt.app;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.ComponentName;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.Settings;
import android.widget.Toast;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * What helps where Android ends Windows. Since Android 12 it allows some 32 processes besides the apps' own ones, for all apps
 * together, and ends those above that. From 14 on there is a switch for it in the developer options, which are hidden until
 * somebody asks for them. Android 12L and 13 keep that switch as a setting, and Android 12 only has the limit itself: there
 * adb on a computer writes it, once, and this shows the line to copy. Makers of phones have limits of their own, for the
 * battery's sake: on Huawei's it is the App launch screen, which this opens where the system has it. All of it is the user's
 * to change: this opens the right page and says what to look for there.
 */
final class Kept {
    private static final String MORE = "https://pocketnt.com/docs/use#when-android-ends-windows";

    // Huawei's App launch, and Honor's, as the versions of their system have named it (the last one is the whole app).
    private static final String[][] APP_LAUNCH = {
        {"com.huawei.systemmanager", "com.huawei.systemmanager.startupmgr.ui.StartupNormalAppListActivity"},
        {"com.huawei.systemmanager", "com.huawei.systemmanager.appcontrol.activity.StartupAppControlActivity"},
        {"com.huawei.systemmanager", "com.huawei.systemmanager.optimize.process.ProtectActivity"},
        {"com.huawei.systemmanager", "com.huawei.systemmanager.optimize.bootstart.BootStartActivity"},
        {"com.hihonor.systemmanager", "com.hihonor.systemmanager.startupmgr.ui.StartupNormalAppListActivity"},
        {"com.hihonor.systemmanager", "com.hihonor.systemmanager.appcontrol.activity.StartupAppControlActivity"},
    };

    private Kept() { }

    static void show(Activity a) {
        List<CharSequence> names = new ArrayList<>();
        List<Runnable> does = new ArrayList<>();
        if (Build.VERSION.SDK_INT >= 34) {
            boolean hidden = Settings.Global.getInt(a.getContentResolver(), Settings.Global.DEVELOPMENT_SETTINGS_ENABLED, 0) == 0;
            if (hidden) {
                names.add(MainActivity.twoLines(a.getString(R.string.kept_phone), a.getString(R.string.kept_phone_about)));
                does.add(() -> open(a, new Intent(Settings.ACTION_DEVICE_INFO_SETTINGS)));
            }
            names.add(MainActivity.twoLines(a.getString(R.string.kept_developer), a.getString(R.string.kept_developer_about)));
            does.add(() -> {
                Intent i = new Intent(Settings.ACTION_APPLICATION_DEVELOPMENT_SETTINGS);
                Bundle at = new Bundle();  // Android's own Settings app goes to the switch and lights it up
                at.putString(":settings:fragment_args_key", "disable_phantom_process_monitor");
                i.putExtra(":settings:show_fragment_args", at).putExtra(":settings:fragment_args_key", "disable_phantom_process_monitor");
                open(a, i);
            });
        } else if (Build.VERSION.SDK_INT >= 31) {
            // Before Android 14 the options have no switch for it: 12L and 13 take a global setting, 12 the limit itself.
            names.add(MainActivity.twoLines(a.getString(R.string.kept_adb), a.getString(R.string.kept_adb_about)));
            does.add(() -> adb(a));
        }
        if (huawei()) {
            names.add(MainActivity.twoLines(a.getString(R.string.kept_huawei), a.getString(R.string.kept_huawei_about)));
            does.add(() -> appLaunch(a));
        }
        names.add(MainActivity.twoLines(a.getString(R.string.kept_battery), a.getString(R.string.kept_battery_about)));
        does.add(() -> open(a, appInfo(a)));
        names.add(a.getString(R.string.kept_more));
        does.add(() -> Help.open(a, MORE));
        AlertDialog d = new AlertDialog.Builder(a).setTitle(R.string.kept_title)
                .setItems(names.toArray(new CharSequence[0]), null)
                .setNegativeButton(R.string.close, null).show();
        // It stays while the user goes to the settings and back: there may be a second step.
        d.getListView().setOnItemClickListener((list, v, i, id) -> does.get(i).run());
    }

    /** The line that adb writes on this Android, once; with how to run it, and a button that copies it. */
    private static void adb(Activity a) {
        boolean newer = Build.VERSION.SDK_INT >= 32;
        String command = newer ? "adb shell settings put global settings_enable_monitor_phantom_procs false"
                : "adb shell device_config put activity_manager max_phantom_processes 2147483647";
        String about = a.getString(newer ? R.string.kept_adb_1213 : R.string.kept_adb_12, command);
        new AlertDialog.Builder(a).setTitle(R.string.kept_adb).setMessage(about)
                .setPositiveButton(R.string.kept_adb_copy, (dialog, w) -> {
                    ClipboardManager clip = a.getSystemService(ClipboardManager.class);
                    clip.setPrimaryClip(ClipData.newPlainText("adb", command));
                    Toast.makeText(a, R.string.kept_adb_copied, Toast.LENGTH_SHORT).show();
                })
                .setNegativeButton(R.string.close, null).show();
    }

    /** Huawei and Honor, whose Battery settings hide what runs in the background off in the App launch screen. */
    private static boolean huawei() {
        String maker = (Build.MANUFACTURER + " " + Build.BRAND).toLowerCase(Locale.ROOT);
        return maker.contains("huawei") || maker.contains("honor");
    }

    /** The system's App launch screen, as this version of it has named it; the app's own page where none of them is there. */
    private static void appLaunch(Activity a) {
        for (String[] name : APP_LAUNCH) {
            try {
                a.startActivity(new Intent().setComponent(new ComponentName(name[0], name[1])));
                return;
            } catch (ActivityNotFoundException | SecurityException e) { /* the next name, or the app's page */ }
        }
        open(a, appInfo(a));
    }

    private static Intent appInfo(Activity a) {
        return new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", a.getPackageName(), null));
    }

    private static void open(Activity a, Intent i) {
        try {
            a.startActivity(i);
        } catch (ActivityNotFoundException | SecurityException e) {
            Help.open(a, MORE);
        }
    }
}
