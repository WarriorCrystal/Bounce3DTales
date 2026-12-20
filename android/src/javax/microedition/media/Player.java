package javax.microedition.media;
public interface Player {
    void prefetch();
    void start();
    void stop();
    void deallocate();
    void close();
    int getState();
    void setLoopCount(int count);
    Control getControl(String type);
}
