package io.github.nilesthump.milktower;

import android.content.res.AssetManager;
import android.util.Log;
import android.widget.Toast;

import dev.axmol.lib.AxmolActivity;

import java.io.IOException;
import java.io.InputStream;
import java.nio.file.DirectoryStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.Arrays;
import java.util.HashSet;
import java.util.Set;

public final class TowerActivity extends AxmolActivity {
    @Override
    protected void onLoadNativeLibraries() {
        // 先同步包内规则，随后才加载 JNI。其他素材由 Axmol 直接读取 APK。
        try {
            installRules(getAssets(), "content", getFilesDir().toPath().resolve("content"));
        } catch (IOException error) {
            Log.e("MilkTower", "无法安装本地规则", error);
            Toast.makeText(this, "无法安装规则，请检查可用空间后重试", Toast.LENGTH_LONG).show();
            finish();
        }
        System.loadLibrary("c++_shared");
        System.loadLibrary("openal");
        super.onLoadNativeLibraries();
    }

    private static void installRules(AssetManager assets, String source, Path destination)
            throws IOException {
        Files.createDirectories(destination);
        String[] entries = assets.list(source);
        if (entries == null || entries.length == 0) {
            throw new IOException("规则目录为空 " + source);
        }
        for (String entry : entries) {
            String asset = source + "/" + entry;
            Path file = destination.resolve(entry);
            if (entry.endsWith(".json")) {
                try (InputStream stream = assets.open(asset)) {
                    Files.copy(stream, file, StandardCopyOption.REPLACE_EXISTING);
                }
            } else {
                installRules(assets, asset, file);
            }
        }
        // 防止安装覆盖后已从 APK 删除的旧卡牌继续生效。
        Set<String> active = new HashSet<>(Arrays.asList(entries));
        try (DirectoryStream<Path> previous = Files.newDirectoryStream(destination, "*.json")) {
            for (Path file : previous) {
                if (!active.contains(file.getFileName().toString())) {
                    Files.delete(file);
                }
            }
        }
    }
}
