package com.nokia.mid.ui;

/* Nokia UI API: backlight / vibra. No such hardware to drive here: accepted and ignored. */
public class DeviceControl {
    private DeviceControl() {}
    public static void setLights(int num, int level) {}
    public static void flashLights(long duration) {}
    public static void startVibra(int freq, long duration) {}
    public static void stopVibra() {}
}
