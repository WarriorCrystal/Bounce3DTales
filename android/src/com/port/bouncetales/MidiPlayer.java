package com.port.bouncetales;
import android.media.MediaPlayer;
import java.io.File;
import java.io.IOException;
import javax.microedition.media.Control;
import javax.microedition.media.Player;
import javax.microedition.media.control.VolumeControl;
public class MidiPlayer implements Player, VolumeControl {
    private MediaPlayer mp = new MediaPlayer();
    private final File file;
    private boolean prepared;
    public MidiPlayer(File file) { this.file = file; }
    public void prefetch() {
        if (mp == null || prepared) return;
        try {
            mp.setDataSource(file.getPath());
            mp.prepare();
            prepared = true;
        } catch (IOException e) {
            android.util.Log.w("BounceTales", "music", e);
        }
    }
    public void start() { prefetch(); if (prepared) mp.start(); }
    public void stop() { if (prepared && mp.isPlaying()) mp.pause(); }
    public void deallocate() { }
    public void close() {
        if (mp != null) mp.release();
        mp = null;
        prepared = false;
    }
    public int getState() { return mp == null ? 0 : mp.isPlaying() ? 400 : 300; }
    public void setLoopCount(int count) { if (mp != null) mp.setLooping(count < 0); }
    public Control getControl(String type) { return this; }
    public int setLevel(int level) {
        if (mp != null) mp.setVolume(level / 100f, level / 100f);
        return level;
    }
}
