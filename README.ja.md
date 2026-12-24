<div align="center">
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/branding/gakumotion-wordmark-dark.svg">
  <img alt="GakuMotion" src="assets/branding/gakumotion-wordmark-light.svg" width="480">
</picture>
<p>A Native Performance Extension for Gakumas</p>
</div>

<p align="center"><a href="README.md">简体中文</a> | <a href="README.en.md">English</a> | <b>日本語</b></p>

GakuMotion は、プラグインホスト GakuLoader 上で動作するゲームネイティブ演出拡張プラグインです。

『学園アイドルマスター』（PC DMM版）の純正キャラクター、衣装、マテリアル、アニメーション、および描画環境をそのまま活用し、外部モーションの再生、表情表現、カメラワーク、ステージ制御機能を提供します。

[インストールガイド](docs/INSTALLATION.ja.md) · [使い方ガイド](docs/USAGE.ja.md) · [トラブルシューティング](docs/TROUBLESHOOTING.ja.md) · [ソースビルド](BUILD_NOTES.md) · [ドキュメント一覧](docs/README.ja.md)

## 対応範囲

現在の対応内容：

| 項目 | 説明 |
| --- | --- |
| **Motion** | MMD/VMD ダンスモーションのインポートと再生 |
| **Facial** | 表情モーフ、視線移動および関連表現 |
| **Camera** | VMD 純正カメラ、キャラ追従カメラ、ソロスタジオ自動フォーカス（`スタジオフォーカス`） |
| **Audio** | 複数フォーマットのローカル音声の同期再生（`.wav`、`.mp3`、`.flac`、`.ogg`、`.oga`、`.m4a` など） |
| **Stage** | 一部シーン、およびカスタムステージ環境と演出表現 |

GakuMotion は現在 Developer Preview 段階です。

長期的な目標は、独立した制作ツールから制御されたインターフェース経由でゲーム内のキャラクター、モーション、カメラ、シーンを呼び出せる、オーケストレーション可能なネイティブ演出基盤の提供です。

**アイドル本来の姿のまま、演出の可能性をさらに広げる。**

## 動作要件とファイル配置

### 前提条件
- OS：Windows 10 / 11 64ビット（x64）
- ランタイム：Microsoft Edge WebView2 Evergreen Runtime（GakuLoader のプラグイン領域に表示される React WebView2 パネル `GakuMotion.UI/` の既定環境です。旧 ImGui は `-LegacyImGui` を明示指定してビルドした場合の互換フォールバック経路のみとなります）
- ホスト：[GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader)（ゲームルート直下の `version.dll` および `WebView2Loader.dll`）
- コアファイル：同一バージョンの `GakuMotion.dll`、`GakuMotion.VmdImporter.Native.dll`、およびフロントエンドアセットディレクトリ `GakuMotion.UI/`

### ファイル配置パス

ゲームを終了した状態で、ゲームルート配下の対応するフォルダにファイルを配置してください：

```text
<ゲームルート>/
├── gakumas.exe
├── version.dll                                  # GakuLoader ホスト
├── WebView2Loader.dll                           # GakuLoader 同梱 WebView2 SDK ローダー
└── GakuLoader/
    ├── plugins/
    │   ├── GakuMotion.dll                       # モーション再生プラグイン
    │   ├── GakuMotion.VmdImporter.Native.dll    # VMD ネイティブインポーター
    │   ├── GakuMotion.UI/                       # GakuMotion React オフラインビルド資産
    │   │   ├── index.html
    │   │   └── assets/
    │   └── GakuBurstBridge.dll                  # オプションのネイティブ物理コンパニオン
    ├── Configs/gakumotion/                      # Motion 設定
    ├── Logs/
    │   ├── gakuloader.log                       # ホストログ
    │   └── gakumotion/                          # インポートおよび診断ログ
    └── PluginData/gakumotion/
        ├── playlist.json                        # プレイリスト
        └── motions/MyDance/                     # 楽曲ごとに独立したサブディレクトリを使用
            ├── motion.gkclip                    # インポート済みボディモーション
            ├── camera.gkcamera                  # カメラ軌道（任意）
            └── song.wav                         # 音声ファイル（任意、.wav/.mp3/.flac/.ogg/.oga/.m4a など）
```

リリースパッケージ一式をそのまま展開するか、[ビルドガイド](BUILD_NOTES.md) に従ってソースからビルドできます。アップグレード時は必ず対応する `GakuMotion.dll`、`GakuMotion.VmdImporter.Native.dll`、`GakuMotion.UI/` をセットで差し替えてください。既存のライブラリ楽曲や個人設定には影響しません。

## 使用方法とショートカットキー

ゲームを起動して「アイドル撮影」画面に入り、以下のショートカットキーとパネルで操作します：

| ショートカットキー | 機能 | 説明 |
| --- | --- | --- |
| **Ctrl+M** | コントロールパネルの表示 / 再フォーカス | 対応するアイドル撮影または更衣室画面でのみ反応します |
| **F9** | 再生 / 一時停止 | 現在のモーションの再生と一時停止を切り替えます |
| **F10** | 再生停止と制御解除 | モーションを停止し、キャラクターをゲーム純正の姿勢へ戻します |

### 基本的な操作手順
1. **パネルを開く**：アイドル撮影スタジオに入った後、**Ctrl+M** を押して GakuMotion コントロールパネルを呼び出します。
2. **素材をインポートする**：「ライブラリ」タブに切り替え、VMD モーション/表情/カメラファイル、`.gkcamera`、`.wav/.mp3/.flac/.ogg/.oga/.m4a` などのローカル音声ファイルをウィンドウへ直接ドラッグ＆ドロップするか、**「ライブラリに追加」** をクリックしてファイルを選択します。
3. **再生とプレビュー**：リスト内の項目にカーソルを合わせるか右クリックメニューから **「プレビュー読込」** をクリックすると1フレーム目を確認できます。再生ボタンをクリックするか項目をダブルクリックすると即座に再生が始まります。
4. **再生・カメラ調整**：
   - 再生位置：画面下部のシークバーのドラッグ、時間指定ジャンプ、および **「詳細再生コントロール」** ポップオーバーでの先頭/末尾フレーム・コマ送り操作に対応しています。
   - 速度とタイミングずれ：全体の再生速度調整に加え、音声およびモーション個別の秒単位オフセット微調整が可能です。
   - カメラとフォーカス：カメラタブと下部バーのクイックメニューで `ゲーム / VMD / 追従 / 注視` を切り替えられます。「ゲーム」を選択するとパラメータを保持したまま Motion のカメラ制御を解除し、ゲーム内の手動カメラ操作に戻ります。「VMD」を選択すると楽曲のカメラワークを再生し、カメラ軌道がない場合はカメラ位置を保持します（旧固定モード設定は読込時に VMD へ移行されます）。ソロ撮影スタジオでカメラ軌道付き VMD を再生する際は既定で自動フォーカスが有効になり、「設定」タブの **「スタジオフォーカス」**（`純正フォーカス / 両目追従 / 頭部追従 / 固定距離`）で調整できます。

各機能の詳細と高度な設定については、[使い方ガイド](docs/USAGE.ja.md) を参照してください。

オプションの `chara-adapter` v1 サービスにより、実際に読み込まれている顔モデルに応じたキャラクター識別情報、表示名、表情フィッティングテーブルを提供できます。GakuMotion は既存の `rinha.facial-fit` v1 とも互換性があります。眉・目のフィッティングはカーブ全体を評価して実際に使用されるキーを判定するため、ウェイト 0 の未検証カーブが検証済みカーブを阻害することはありません。他のプラグインからは `gakumotion.actor/v1` 経由で選択中キャラクターの識別情報と顔スナップショットを読み取ったり（[GakuMotionActor.h](include/GakuMotionActor.h)）、`gakumotion.control/v1` および `GakuAutoTools` 自動化インターフェース経由で演出の制御や診断収集を行ったりできます（詳細は [Control API v1](docs/CONTROL_API_V1.md) および [MCP ツールマニュアル](docs/MCP_TOOLS.md) を参照）。

## よくある質問

GakuMotion は現在も活発に開発中です。既知の制限事項については [既知の問題](docs/KNOWN_ISSUES.ja.md) を参照してください。

1. **VMD モーション素材はどこで入手できますか？**
   - GakuMotion 自体は MMD モーション素材の提供や配布を行っていません。Bilibili、ニコニコ動画、BowlRoll などのプラットフォームで、MMD 制作者が公開・配布しているモーションを探すことができます。
   - ダウンロード・使用する前に、制作者の配布規約を確認し、改変・再配布・商用利用・クレジット表記などの条件に注意してください。
   - GakuMotion ではモーションの出所を管理しやすいよう、楽曲ごとに作者情報を手動で入力できます。VMD 形式には標準化された作者やライセンス情報が含まれていないため、関連情報はユーザー自身で入力してください。
   - 作品を公開する際は、使用する素材の配布ルールに従って関係する制作者をクレジットしてください。
2. **Ctrl+M を押してもパネルが開かない**：
   - GakuMotion はアイドル撮影および指定の更衣室画面でのみ有効化されます。ホーム画面、通常ライブ、プロデュース育成、未対応ページでは安全のため既定で無効化されており、キー入力には反応しません。
   - `GakuLoader/Logs/gakuloader.log` を確認し、`GakuMotion.dll` が正常に読み込まれているか確認してください。
3. **制御中に公式の撮影ボタンが押せない**：
   - GakuMotion がキャラクターボーンを制御している間、カメラや姿勢の競合を防ぐため、ゲーム純正の手動撮影ボタンは自動的にロックされます。再生を停止（**F10**）するか制御を解除すると元に戻ります。詳細は [シーン入場条件と撮影保護の境界](docs/USAGE.ja.md#1-コントロールパネルを開く) を参照してください。
4. **再生速度が 1.0 倍以外のときに音が出ない**：
   - ホストに `GakuAudio`（`gakuaudio.core/v1`）が読み込まれている場合は、実効速度 `0.05x–4.0x` の可変速度再生に対応します。旧版 Windows MCI バックエンドへフォールバックしている場合、音声のタイムストレッチができず、実効速度（`全体再生速度 × 楽曲ファイル速度`）が `1.0` でないときはミュートされ、`1.0` に戻すと現在位置から再生が再開されます。たとえば MCI モードでは全体 0.5 倍・楽曲ファイル 2 倍であれば音付き再生が可能ですが、全体速度だけを 1.0 に戻しても音声が復帰しない場合があります。詳細は [再生タイミング](docs/PLAYBACK_TIMING.md) を参照してください。
5. **その他のトラブルシューティング**：
   - インポートエラーやモデルの変形が発生した場合は、[トラブルシューティング](docs/TROUBLESHOOTING.ja.md) を参照してください。GakuMotion では再生キャラクターが `花海咲季` の場合の問題を優先的に検証・対応しています。

## ソースからのビルド

ソースからビルドするには Windows x64 環境、Visual Studio 2022（またはそれ以降、MSVC C++20 ツールセットを含む）、.NET 8 SDK、および Node.js 24（`frontend/` 内の React UI ビルド用）が必要です。

対象リポジトリの [ビルドガイド](BUILD_NOTES.md) に記載されたコマンドに従ってビルドしてください。ビルド完了後、`GakuMotion.dll`、`GakuMotion.VmdImporter.Native.dll`、`GakuMotion.UI/` をまとめてゲームの `GakuLoader/plugins/` に配置し、ゲームを再起動してください。

## 関連プロジェクト
### 依存プロジェクト
- [GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader)：プラグインホスト、キー入力ディスパッチ、コントロールウィンドウ支援を提供。
- [KineTexture](https://github.com/crested-ezios/KineTexture)：低レイヤーの順運動学、数値計算、モーションサンプリング機能を提供。
- [GakuBurstBridge](https://github.com/crested-ezios/GakuBurstBridge)：公式 Burst 物理演算にモーション入力を読み取らせるためのオプションのネイティブ物理コンパニオンライブラリ。
- MOD ソースコードは [MIT ライセンス](LICENSE) に準拠し、サードパーティコンポーネントは各ライセンスに従います。詳細は [サードパーティ通知](THIRD_PARTY_NOTICES.md) を参照してください。
### 参考プロジェクトと謝辞
GakuMotion の開発にあたり、MMD モーションエコシステム、ゲーム MOD ツール、および関連研究を参考にさせていただきました。モーション仕様の検証、互換性調査、技術設計にご協力いただいた以下のプロジェクト・皆様に感謝いたします。
 - [Chinosk - Gakumas Localify](https://git.chinosk6.cn/chinosk/gkms-localify-dmm) — ネイティブプラグイン互換エコシステム。
 - [KagaminTheMirror - Gakumas VRify](https://github.com/KagaminTheMirror/gakumas-VRify) — オリジナル VR 互換エコシステム（対応フォークは [GakuVRify](https://github.com/crested-ezios/gakumas-VRify)）。
 - [三目YYB - YYB Hatsune Miku_Default](https://www.bilibili.com/video/BV1Bg411D7Me/) — GakuMotion VMD Source Evaluator 研究における重要な MMD/PMX リファレンスモデル。
 - [樋口優 - MikuMikuDance](https://www.nicovideo.jp/watch/sm2420025) — VMD のオリジナル実行環境。
 - [Mogg - MikuMikuMoving](https://sites.google.com/site/mikumikumovingeng/) — モーション表現の検証に用いたもう一つの独立した MMD 実行環境。
 - [powroupi / メンテナー各位 - blender_mmd_tools](https://github.com/powroupi/blender_mmd_tools) — MMD データ構造および挙動研究の参考資料。
 - [Countd360 - MMD Director](https://www.patreon.com/posts/mmd-director-pv-55604378) — HS2/AI/KK/KKS CharaStudio における VMD 再生・演出ツールの先行事例。
 - [ifui小灰灰 / ArinLee](https://arin3000.github.io/) — 学マスのアニメーションおよびネイティブ表現に関する研究。
 - [nijinekoyo - Gakuen-idolmaster-ab-decrypt](https://github.com/nijinekoyo/Gakuen-idolmaster-ab-decrypt) — バージョン調査の知見を提供。
 - [Akisaira](https://github.com/Akisaira) — 初期の互換性調査におけるエージェント実行枠をご支援いただきました。
