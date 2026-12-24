package dev.wess.phoenix.launcher;

import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageInstaller;
import android.os.Bundle;
import android.widget.Toast;

public final class InstallResult extends Activity {
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        Intent data = getIntent();
        int status = data.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
        if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
            Intent prompt = data.getParcelableExtra(Intent.EXTRA_INTENT);
            if (prompt != null) startActivity(prompt);
        } else {
            String message = status == PackageInstaller.STATUS_SUCCESS ? "Phoenix установлен"
                    : status == PackageInstaller.STATUS_FAILURE_ABORTED ? "Установка отменена"
                    : "Android отклонил установку · код " + status;
            Toast.makeText(this, message, Toast.LENGTH_LONG).show();
        }
        finish();
    }
}
