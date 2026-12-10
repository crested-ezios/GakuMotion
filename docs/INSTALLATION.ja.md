[简体中文](INSTALLATION.md) | [English](INSTALLATION.en.md) | **日本語**

# インストールと更新

GakuMotion は Windows x64 版『学園アイドルマスター』（PC DMM版）において GakuLoader 経由で読み込まれます。

## インストール構成

```text
<ゲームルート>/
  gakumas.exe
  version.dll
  WebView2Loader.dll
  GakuLoader/
    plugins/
      GakuMotion.dll
      GakuMotion.VmdImporter.Native.dll
      GakuMotion.UI/                    # WebView2 React フロントエンドオフラインビルド
        index.html
        assets/
      GakuBurstBridge.dll               # オプションのコンパニオンライブラリ
    Configs/gakumotion/
      control.json
      bone_overrides.json
      facial_weights.json
      initial_position.json
      camera.json
      sole_measurement.json
      stage.json
      stage_studio.json
      ensembles/
        <プリセット名>.json
    PluginData/gakumotion/
      motions/<楽曲ディレクトリ>/
      playlist.json
    Logs/gakumotion/
    Temp/gakumotion/transactions/
    tools/
```

設定ファイルは必要に応じて自動生成されます。初回初期化時に空のライブラリが作成されるため、更新前にあらかじめ曲を追加しておく必要はありません。楽曲ディレクトリにはボディ用 `motion.gkclip`、表情、カメラ、複数形式のローカル音声（`.wav`/`.mp3`/`.flac`/`.ogg`/`.oga`/`.m4a` など）、カバー画像、メタデータ、ユーザー付属ファイルを含めることができます。移動やバックアップを行う際は楽曲ディレクトリごと保持してください。ユーザーモーションファイルの格納先は `PluginData/gakumotion/motions/` です。

2つの Motion DLL と `GakuMotion.UI/` は同一の対応パッケージのものを使用し、同じプラグインディレクトリに配置してください。実行環境には Microsoft Edge WebView2 Evergreen Runtime がインストールされている必要があります（ホスト側の `version.dll` と `WebView2Loader.dll` は GakuLoader により提供されます）。

## 初回利用手順

1. ゲームを正常に終了した状態で、対応パッケージをゲームルートディレクトリへ展開します。
2. ゲームを起動してアイドル撮影に入り、`Ctrl+M` を押して Motion パネルを開きます。
3. 「ライブラリに追加」をクリックするか VMD をドラッグ＆ドロップします。表情、カメラ、音声ファイル（`.wav`/`.mp3`/`.flac`/`.ogg`/`.oga`/`.m4a` など）も同時に添付できます。
4. 楽曲を選択してプレビュー読込または再生を行います。`F9` で一時停止/再開、`F10` で停止して制御を解除します。

## 更新と復元

更新前にゲームを終了し、現在のプログラム本体、設定、および楽曲ライブラリ一式をバックアップしたうえで、対応バージョンの `GakuMotion.dll`、`GakuMotion.VmdImporter.Native.dll`、`GakuMotion.UI/` を同時に差し替えてください。

[使い方ガイド](USAGE.ja.md) · [トラブルシューティング](TROUBLESHOOTING.ja.md)
