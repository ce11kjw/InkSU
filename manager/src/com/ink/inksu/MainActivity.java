package com.ink.inksu;

import android.app.Activity;
import android.graphics.Color;
import android.graphics.Typeface;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.InputStreamReader;
import java.util.ArrayList;
import java.util.List;

/**
 * InkSU 管理器 v0.1
 * 四块：守护进程状态 / 待批请求（逐条批准） / uid 策略 / root 命令。
 */
public class MainActivity extends Activity {

    private static final String BASE = "/data/adb/inksu";
    private static final String PEND = BASE + "/pending";

    private TextView statusView;
    private LinearLayout pendingList;
    private TextView outputView;
    private EditText cmdInput;
    private EditText uidInput;
    private final Handler ui = new Handler(Looper.getMainLooper());

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(buildUi());
        refresh();
    }

    private View buildUi() {
        ScrollView scroll = new ScrollView(this);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(40, 56, 40, 48);
        root.setBackgroundColor(Color.WHITE);
        scroll.addView(root);

        TextView title = new TextView(this);
        title.setText("InkSU");
        title.setTextSize(24f);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setTextColor(Color.BLACK);
        root.addView(title);

        TextView subtitle = new TextView(this);
        subtitle.setText("自研 root 管理器 v0.1");
        subtitle.setTextSize(12f);
        subtitle.setTextColor(0xFF888888);
        subtitle.setPadding(0, 4, 0, 16);
        root.addView(subtitle);

        root.addView(section("状态"));
        statusView = new TextView(this);
        statusView.setTextSize(13f);
        statusView.setTextColor(0xFF444444);
        statusView.setLineSpacing(6f, 1f);
        root.addView(statusView);

        Button refreshBtn = new Button(this);
        refreshBtn.setText("刷新");
        refreshBtn.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                refresh();
            }
        });
        root.addView(refreshBtn);

        root.addView(section("待批请求"));
        pendingList = new LinearLayout(this);
        pendingList.setOrientation(LinearLayout.VERTICAL);
        root.addView(pendingList);

        root.addView(section("策略（uid allow / deny）"));
        uidInput = new EditText(this);
        uidInput.setHint("输入 uid，例如 10303");
        uidInput.setInputType(InputType.TYPE_CLASS_NUMBER);
        root.addView(uidInput);

        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        Button allow = new Button(this);
        allow.setText("允许");
        allow.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                setPolicy(uidInput.getText().toString().trim(), "allow");
            }
        });
        Button deny = new Button(this);
        deny.setText("拒绝");
        deny.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                setPolicy(uidInput.getText().toString().trim(), "deny");
            }
        });
        row.addView(allow, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        row.addView(deny, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        root.addView(row);

        root.addView(section("执行命令"));
        cmdInput = new EditText(this);
        cmdInput.setHint("id");
        cmdInput.setInputType(InputType.TYPE_CLASS_TEXT);
        root.addView(cmdInput);

        Button run = new Button(this);
        run.setText("以 root 执行");
        run.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                runCmd(cmdInput.getText().toString());
            }
        });
        root.addView(run);

        outputView = new TextView(this);
        outputView.setTextSize(12f);
        outputView.setTextColor(0xFF1A1A1A);
        outputView.setTypeface(Typeface.MONOSPACE);
        outputView.setTextIsSelectable(true);
        outputView.setPadding(0, 14, 0, 0);
        root.addView(outputView);

        return scroll;
    }

    private TextView section(String text) {
        TextView tv = new TextView(this);
        tv.setText(text);
        tv.setTextSize(14f);
        tv.setTypeface(Typeface.DEFAULT_BOLD);
        tv.setTextColor(Color.BLACK);
        tv.setPadding(0, 28, 0, 8);
        return tv;
    }

    private void refresh() {
        new Thread(new Runnable() {
            @Override
            public void run() {
                final String ps = sh("ps -A | grep inkd | head -2").trim();
                final List<String[]> items = readPending();
                ui.post(new Runnable() {
                    @Override
                    public void run() {
                        statusView.setText("守护进程: " + (ps.isEmpty() ? "未运行" : "运行中")
                                + "\n通道: abstract socket @inksu"
                                + "\n策略文件: " + BASE + "/policy"
                                + (ps.isEmpty() ? "" : "\n" + ps));
                        renderPending(items);
                    }
                });
            }
        }).start();
    }

    /** 返回 [id, 命令原文] 列表。 */
    private List<String[]> readPending() {
        List<String[]> out = new ArrayList<String[]>();
        File[] files = new File(PEND).listFiles();
        if (files == null) return out;
        for (File f : files) {
            String n = f.getName();
            if (!n.endsWith(".req")) continue;
            String id = n.substring(0, n.length() - 4);
            out.add(new String[]{id, readFile(f).trim()});
        }
        return out;
    }

    private void renderPending(List<String[]> items) {
        pendingList.removeAllViews();
        if (items.isEmpty()) {
            TextView tv = new TextView(this);
            tv.setText("（无待处理请求）");
            tv.setTextSize(13f);
            tv.setTextColor(0xFF999999);
            tv.setPadding(0, 4, 0, 4);
            pendingList.addView(tv);
            return;
        }
        for (String[] it : items) {
            final String id = it[0];
            LinearLayout card = new LinearLayout(this);
            card.setOrientation(LinearLayout.VERTICAL);
            card.setPadding(0, 10, 0, 10);

            TextView cmd = new TextView(this);
            cmd.setText(id + "\n" + it[1]);
            cmd.setTextSize(12f);
            cmd.setTextColor(0xFF333333);
            cmd.setTypeface(Typeface.MONOSPACE);
            card.addView(cmd);

            LinearLayout btns = new LinearLayout(this);
            btns.setOrientation(LinearLayout.HORIZONTAL);
            Button ok = new Button(this);
            ok.setText("批准");
            ok.setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    decide(id, "allow");
                }
            });
            Button no = new Button(this);
            no.setText("拒绝");
            no.setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View v) {
                    decide(id, "deny");
                }
            });
            btns.addView(ok, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            btns.addView(no, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            card.addView(btns);
            pendingList.addView(card);
        }
    }

    private void decide(String id, String verdict) {
        sh("echo " + verdict + " > " + PEND + "/" + id + ".res");
        refresh();
    }

    private void setPolicy(String uid, String mode) {
        if (uid.isEmpty()) {
            outputView.setText("uid 不能为空");
            return;
        }
        sh("mkdir -p " + BASE + " && grep -v \"^" + uid + " \" " + BASE + "/policy 2>/dev/null > /data/local/tmp/pol; "
                + "echo \"" + uid + " " + mode + "\" >> /data/local/tmp/pol; cp /data/local/tmp/pol " + BASE + "/policy");
        outputView.setText("策略已写入: " + uid + " " + mode);
    }

    private void runCmd(final String cmd) {
        if (cmd.trim().isEmpty()) return;
        outputView.setText("$ " + cmd + "\n执行中…");
        new Thread(new Runnable() {
            @Override
            public void run() {
                final String out = sh(cmd);
                ui.post(new Runnable() {
                    @Override
                    public void run() {
                        outputView.setText("$ " + cmd + "\n" + out);
                    }
                });
            }
        }).start();
    }

    private String sh(String cmd) {
        Process p = null;
        try {
            p = Runtime.getRuntime().exec(new String[]{"su", "-c", cmd});
            StringBuilder sb = new StringBuilder();
            String line;
            BufferedReader r = new BufferedReader(new InputStreamReader(p.getInputStream()));
            while ((line = r.readLine()) != null) sb.append(line).append('\n');
            BufferedReader e = new BufferedReader(new InputStreamReader(p.getErrorStream()));
            while ((line = e.readLine()) != null) sb.append(line).append('\n');
            p.waitFor();
            return sb.toString();
        } catch (Throwable t) {
            return "执行失败: " + t;
        } finally {
            if (p != null) try { p.destroy(); } catch (Throwable ignored) { }
        }
    }

    private String readFile(File f) {
        try {
            BufferedReader r = new BufferedReader(new FileReader(f));
            StringBuilder sb = new StringBuilder();
            String line;
            while ((line = r.readLine()) != null) sb.append(line).append('\n');
            r.close();
            return sb.toString();
        } catch (Throwable t) {
            return "";
        }
    }
}
