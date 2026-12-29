package org.example.abihost;

import android.app.Activity;
import android.os.Bundle;
import android.view.Gravity;
import android.widget.TextView;

public final class MainActivity extends Activity {
    private static native String compiledAbi();

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        TextView output = new TextView(this);
        output.setGravity(Gravity.CENTER);
        output.setTextSize(22);
        System.loadLibrary("abi_probe");
        output.setText("Loaded ABI: " + compiledAbi());
        setContentView(output);
    }
}
