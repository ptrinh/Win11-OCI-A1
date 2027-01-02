package com.pocketnt.app;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Build;
import android.os.Environment;
import android.os.storage.StorageManager;
import android.os.storage.StorageVolume;

import java.io.File;
import java.util.ArrayList;
import java.util.List;

/**
 * SD cards and USB drives, which Android has mounted, as drives from F: on. E: is for discs. A card keeps its letter, since programs
 * may be installed on it, and a session is told of the known ones that are not there, too: such a drive comes once its card does.
 * "All files access" covers them from Android 11 on; before, apps may not write to them.
 */
final class Cards {
    private static final String LETTERS = "FGH";  // the kernel has no numbers for more (add_drive)

    static final class Card {
        final char letter;
        final String id, label;
        final File folder;

        Card(char letter, String id, File folder, String label) {
            this.letter = letter;
            this.id = id;
            this.folder = folder;
            this.label = label;
        }
    }

    private Cards() { }

    /** All that are known, by their letters. */
    static synchronized List<Card> all(Context ctx) {
        Card[] known = new Card[LETTERS.length()];
        List<Card> cards = new ArrayList<>();
        if (Build.VERSION.SDK_INT < 30) return cards;
        SharedPreferences prefs = ctx.getSharedPreferences("app", Context.MODE_PRIVATE);
        for (int i = 0; i < known.length; i++) {
            String[] card = prefs.getString("drive " + LETTERS.charAt(i), "").split("\n");
            if (card.length == 3) known[i] = new Card(LETTERS.charAt(i), card[0], new File(card[1]), card[2]);
        }
        boolean[] here = new boolean[known.length];
        List<Card> fresh = new ArrayList<>();
        for (StorageVolume v : ctx.getSystemService(StorageManager.class).getStorageVolumes()) {
            String state = v.getState(), id = v.getUuid();
            File folder = v.getDirectory();
            if (v.isPrimary() || id == null || folder == null
                    || !state.equals(Environment.MEDIA_MOUNTED) && !state.equals(Environment.MEDIA_MOUNTED_READ_ONLY)) continue;
            String label = String.valueOf(v.getDescription(ctx)).replaceAll("\\p{Cntrl}", " ").trim();
            if (label.length() > 32) label = label.substring(0, 32).trim();
            int at = 0;
            while (at < known.length && (known[at] == null || !known[at].id.equals(id))) at++;
            if (at == known.length) fresh.add(new Card(' ', id, folder, label.isEmpty() ? id : label));
            else here[at] = true;
        }
        for (Card c : fresh) {
            // A letter that nobody has, else that of a card that is not here.
            int at = 0;
            while (at < known.length && known[at] != null) at++;
            if (at == known.length) for (at = 0; at < known.length && here[at]; at++) { }
            if (at == known.length) break;
            here[at] = true;
            known[at] = new Card(LETTERS.charAt(at), c.id, c.folder, c.label);
            prefs.edit().putString("drive " + LETTERS.charAt(at), c.id + "\n" + c.folder + "\n" + c.label).apply();
        }
        for (Card c : known) if (c != null) cards.add(c);
        return cards;
    }
}
