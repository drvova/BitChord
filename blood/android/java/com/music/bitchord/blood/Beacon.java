package com.music.bitchord.blood;

import android.content.Context;
import android.net.nsd.NsdManager;
import android.net.nsd.NsdServiceInfo;

/**
 * Tells the network where a BitChord on a computer can call this device, for `app/pc.blood`. The listening itself is in
 * `net/door.c`. Runs on the main thread.
 */
final class Beacon {
    private static NsdManager.RegistrationListener on;

    /** "beacon", the port, the id and the name; or only "beacon" to be silent again. */
    static void order(Context c, String[] order) {
        NsdManager nsd = (NsdManager) c.getApplicationContext().getSystemService(Context.NSD_SERVICE);
        if (nsd == null) return;
        if (on != null) {
            try { nsd.unregisterService(on); } catch (IllegalArgumentException gone) { }
            on = null;
        }
        if (order.length < 4) return;
        NsdServiceInfo info = new NsdServiceInfo();
        info.setServiceName(order[3]);
        info.setServiceType("_bitchord._tcp");
        info.setPort(Integer.parseInt(order[1]));
        info.setAttribute("id", order[2]);
        info.setAttribute("v", "1");
        info.setAttribute("platform", "android");
        NsdManager.RegistrationListener mine = new NsdManager.RegistrationListener() {
            @Override public void onServiceRegistered(NsdServiceInfo i) { }
            // Then the computer finds it by asking every address for the port.
            @Override public void onRegistrationFailed(NsdServiceInfo i, int error) { }
            @Override public void onServiceUnregistered(NsdServiceInfo i) { }
            @Override public void onUnregistrationFailed(NsdServiceInfo i, int error) { }
        };
        try { nsd.registerService(info, NsdManager.PROTOCOL_DNS_SD, mine); on = mine; }
        catch (RuntimeException refused) { }
    }
}
