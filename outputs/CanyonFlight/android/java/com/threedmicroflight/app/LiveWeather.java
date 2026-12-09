package com.threedmicroflight.app;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.FileWriter;
import java.io.InputStream;
import java.io.ByteArrayOutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.Locale;
import org.json.JSONArray;
import org.json.JSONObject;

/** Real-time weather for the "Real-time (METAR)" weather setting (Thor only).
 *  The native side (source/live_weather.c) writes files/weather_request.txt with a
 *  latitude/longitude box; this thread fetches the METARs in that box from
 *  aviationweather.gov (NOAA Aviation Weather Center, US government data, public
 *  domain) and writes files/live_weather.txt, one line per station:
 *  S icao lat lon elev_m wdir(-1 VRB, -2 missing) wspd_kt gust_kt vis_m temp_c wx obs_unix n {cover_okta base_m_agl}
 *  R icao raw-METAR. Nothing else is sent: no account, no device or user data. */
final class LiveWeather implements Runnable {
    private final File dir;
    LiveWeather(File dir) { this.dir = dir; }

    static void start(File dir) {
        if (dir == null) return;
        Thread t = new Thread(new LiveWeather(dir), "live-weather");
        t.setDaemon(true);
        t.start();
    }

    @Override public void run() {
        File request = new File(dir, "weather_request.txt");
        while (true) {
            try {
                Thread.sleep(1000);
                if (!request.exists()) continue;
                String box;
                try (BufferedReader r = new BufferedReader(new FileReader(request))) { box = r.readLine(); }
                request.delete();
                if (box == null) continue;
                String[] p = box.trim().split("\\s+");
                if (p.length != 4) continue;
                write(fetch(p));
            } catch (InterruptedException e) {
                return;
            } catch (Throwable e) {
                write("E " + e.getClass().getSimpleName() + "\n");
            }
        }
    }

    private String fetch(String[] p) throws Exception {
        String url = "https://aviationweather.gov/api/data/metar?format=json&bbox=" + p[0] + "," + p[1] + "," + p[2] + "," + p[3];
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
        c.setConnectTimeout(10000);
        c.setReadTimeout(15000);
        c.setRequestProperty("User-Agent", "3DMicroFlight-Thor");
        c.setRequestProperty("Accept", "application/json");
        int code = c.getResponseCode();
        if (code == 204) return "E no stations\n";
        if (code != 200) return "E http " + code + "\n";
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        try (InputStream in = c.getInputStream()) {
            byte[] buf = new byte[16384];
            for (int n; (n = in.read(buf)) > 0; ) bytes.write(buf, 0, n);
        }
        JSONArray list = new JSONArray(bytes.toString("UTF-8"));
        StringBuilder out = new StringBuilder();
        StringBuilder raw = new StringBuilder();
        for (int i = 0; i < list.length() && i < 96; i++) {
            JSONObject m = list.getJSONObject(i);
            String id = m.optString("icaoId", "");
            if (id.isEmpty() || m.isNull("lat") || m.isNull("lon")) continue;
            Object wd = m.opt("wdir");
            double wdir = wd instanceof Number ? ((Number) wd).doubleValue() : "VRB".equals(wd) ? -1 : -2;
            double wspd = m.isNull("wspd") ? -1 : m.optDouble("wspd", -1);
            double wgst = m.isNull("wgst") ? -1 : m.optDouble("wgst", -1);
            if (wspd < 0 && wdir >= -1) wdir = -2;
            double temp = m.isNull("temp") ? 15 : m.optDouble("temp", 15);
            double elev = m.isNull("elev") ? 0 : m.optDouble("elev", 0);
            long obs = m.isNull("obsTime") ? 0 : m.optLong("obsTime", 0);
            String wx = m.isNull("wxString") ? "" : m.optString("wxString", "");
            StringBuilder layers = new StringBuilder();
            int n = 0;
            JSONArray clouds = m.optJSONArray("clouds");
            if (clouds != null) for (int k = 0; k < clouds.length() && n < 4; k++) {
                JSONObject cl = clouds.getJSONObject(k);
                int okta = okta(cl.optString("cover", ""));
                if (okta <= 0 || cl.isNull("base")) continue;
                layers.append(String.format(Locale.US, " %d %.0f", okta, cl.optDouble("base", 0) * 0.3048));
                n++;
            }
            out.append(String.format(Locale.US, "S %s %.4f %.4f %.0f %.0f %.0f %.0f %.0f %.1f %d %d %d%s\n",
                id, m.getDouble("lat"), m.getDouble("lon"), elev, wdir, wspd, wgst, visibility(m.opt("visib")), temp, flags(wx, m.optString("rawOb", "")), obs, n, layers));
            String text = m.optString("rawOb", "").replace('\n', ' ');
            if (!text.isEmpty()) raw.append("R ").append(id).append(' ').append(text).append('\n');
        }
        if (out.length() == 0) return "E no stations\n";
        return out.append(raw).toString();
    }

    private static int okta(String cover) {
        switch (cover) {
            case "FEW": return 2;
            case "SCT": return 4;
            case "BKN": return 6;
            case "OVC": case "OVX": case "VV": return 8;
            default: return 0;
        }
    }

    /** Statute miles ("10+", 3, "1/2", "M1/4") to metres. */
    private static double visibility(Object v) {
        if (v instanceof Number) return ((Number) v).doubleValue() * 1609.34;
        if (v == null) return 16093;
        String s = v.toString().replace("+", "").replace("M", "").trim();
        try {
            double miles = 0;
            for (String part : s.split(" ")) {
                int slash = part.indexOf('/');
                miles += slash > 0 ? Double.parseDouble(part.substring(0, slash)) / Double.parseDouble(part.substring(slash + 1)) : Double.parseDouble(part);
            }
            return miles * 1609.34;
        } catch (NumberFormatException e) {
            return 16093;
        }
    }

    /** Matches LIVE_* in include/live_weather.h. */
    private static int flags(String wx, String raw) {
        int f = 0;
        /* Storm clouds nearby, not at the station: VCTS, a CB/TCU cloud group, distant lightning. */
        if (wx.contains("VCTS") || raw.matches(".*\\b(FEW|SCT|BKN|OVC)\\d{3}(CB|TCU)\\b.*") || raw.contains("LTG")) f |= 64;
        for (String token : wx.split("\\s+")) {
            if (token.isEmpty() || token.startsWith("VC")) continue;
            if (token.contains("TS")) f |= 4;
            if (token.contains("RA") || token.contains("DZ") || token.contains("GR") || token.contains("GS") || token.contains("UP")) f |= 1;
            if (token.contains("SN") || token.contains("SG") || token.contains("PL") || token.contains("IC")) f |= 2;
            if (token.contains("FG") || token.contains("BR") || token.contains("HZ") || token.contains("FU") || token.contains("DU")) f |= 8;
            if (token.startsWith("+")) f |= 16;
            if (token.contains("SH")) f |= 32;
        }
        return f;
    }

    private void write(String body) {
        try {
            File tmp = new File(dir, "live_weather.tmp");
            try (FileWriter w = new FileWriter(tmp)) { w.write("T " + System.currentTimeMillis() / 1000 + "\n" + body); }
            tmp.renameTo(new File(dir, "live_weather.txt"));
        } catch (Exception ignored) { }
    }
}
