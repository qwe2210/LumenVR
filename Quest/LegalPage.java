// SPDX-License-Identifier: Apache-2.0
package studio.lumen.bridge;

import android.graphics.Typeface;
import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;

/** Offline reader. Only the selected document is laid out, once per opening. */
final class LegalPage {
    private static final int ROWS = 14, ITEMS = 12, SIZE = 27;
    private final ArrayList<String[]> entries = new ArrayList<>();
    private final ArrayList<String> lines = new ArrayList<>();
    private int directory, selected = -1, page;

    private BufferedReader reader(Lumen ui, String path) throws IOException {
        return new BufferedReader(new InputStreamReader(
            ui.getAssets().open("licenses/" + path), StandardCharsets.UTF_8));
    }

    void open(Lumen ui) {
        directory = 0;
        selected = -1;
        lines.clear();
        entries.clear();
        try (BufferedReader in = reader(ui, "index.tsv")) {
            for (String line; (line = in.readLine()) != null;) {
                String[] entry = line.split("\t", 2);
                if (entry.length == 2) entries.add(entry);
            }
        } catch (IOException e) {
            ui.note = "无法读取许可目录";
            return;
        }
        ui.page = "licenses";
    }

    private void read(Lumen ui, int index) {
        lines.clear();
        ui.paint.setTypeface(Typeface.DEFAULT);
        ui.paint.setTextSize(SIZE);
        try (BufferedReader in = reader(ui, entries.get(index)[0])) {
            for (String line; (line = in.readLine()) != null;) {
                line = line.replace("\t", "    ");
                if (line.isEmpty()) lines.add("");
                for (int start = 0; start < line.length();) {
                    int count = ui.paint.breakText(line, start, line.length(), true, 1270, null);
                    int end = start + Math.max(count, 1);
                    if (end < line.length()) {
                        int space = line.lastIndexOf(' ', end - 1);
                        if (space > start + count / 2) end = space + 1;
                    }
                    lines.add(line.substring(start, end));
                    start = end;
                }
            }
        } catch (IOException e) {
            ui.note = "无法读取许可文件";
            return;
        }
        page = 0;
        selected = index;
    }

    void back(Lumen ui) {
        if (selected < 0) ui.page = ui.online ? "home" : "pair";
        selected = -1;
        lines.clear();
    }

    void draw(Lumen ui) {
        boolean index = selected < 0;
        ui.btn(index ? "返回" : "许可目录", 1100, 111, 264, 82, ui.mint, () -> back(ui));
        if (index) {
            ui.heading("开源许可与版权");
            for (int i = 0; i < ITEMS && directory * ITEMS + i < entries.size(); i++) {
                int item = directory * ITEMS + i;
                ui.btn(entries.get(item)[1], 76 + i % 2 * 654, 220 + i / 2 * 99,
                    634, 85, ui.slate, () -> read(ui, item));
            }
        } else {
            ui.label(entries.get(selected)[1], 76, 174, 44, ui.ink, true);
            for (int i = 0; i < ROWS && page * ROWS + i < lines.size(); i++)
                ui.label(lines.get(page * ROWS + i), 78, 239 + 35 * i, SIZE, ui.ink, false);
        }
        int current = index ? directory : page;
        int total = index ? (entries.size() + ITEMS - 1) / ITEMS : (lines.size() + ROWS - 1) / ROWS;
        if (total <= 1) return;
        int y = index ? 27 : 736;
        int x = index ? 410 : 76;
        if (current > 0) ui.btn("上一页", x, y, 210, 78, ui.slate, () -> {
            if (index) directory--; else page--;
        });
        ui.label((current + 1) + " / " + total, x + 262, y + 51, 30, ui.muted, false);
        if (current + 1 < total) ui.btn("下一页", x + 446, y, 210, 78, ui.slate, () -> {
            if (index) directory++; else page++;
        });
    }
}
