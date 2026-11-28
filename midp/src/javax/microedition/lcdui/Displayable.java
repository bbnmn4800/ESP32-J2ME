package javax.microedition.lcdui;

import java.util.Vector;

public abstract class Displayable {
    private CommandListener commandListener;
    private final Vector<Command> commands = new Vector<>();
    private String title;

    public int getWidth()  { return Display.screenWidth(); }
    public int getHeight() { return Display.screenHeight(); }
    public boolean isShown() { return Display.currentShown() == this; }

    public String getTitle() { return title; }
    public void setTitle(String s) { title = s; }

    public void addCommand(Command c) {
        if (c == null) throw new NullPointerException();
        if (!commands.contains(c)) commands.addElement(c);
    }
    public void removeCommand(Command c) { commands.removeElement(c); }
    public void setCommandListener(CommandListener l) { commandListener = l; }
    protected CommandListener getCommandListener() { return commandListener; }

    private static boolean negative(int type) {
        return type == Command.BACK || type == Command.EXIT || type == Command.CANCEL || type == Command.STOP;
    }

    /* Nokia-style soft-key mapping: right soft key = the "negative" command (Back/Exit/Cancel/
     * Stop) with the best priority, left soft key = the best of the rest. A lone negative
     * command still goes right. */
    Command softCommand(boolean left) {
        Command best = null;
        for (int i = 0; i < commands.size(); i++) {
            Command c = commands.elementAt(i);
            if (negative(c.getCommandType()) == left) continue;
            if (best == null || c.getPriority() < best.getPriority()) best = c;
        }
        return best;
    }

    /** Fire a soft-key command; true if one was mapped (and the key is consumed). */
    boolean fireSoftKey(boolean left) {
        Command c = softCommand(left);
        if (c == null || commandListener == null) return false;
        commandListener.commandAction(c, this);
        return true;
    }
}
