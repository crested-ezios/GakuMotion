import type { UiLanguage } from './protocol/coreTypes'

const copy = {
  all: ['整曲', '整曲', 'Full track', '全曲'],
  range: ['自定义区间', '自訂區間', 'Custom range', '範囲指定'],
  selection: ['导出范围', '匯出範圍', 'Export range', '出力範囲'],
  in: ['入点', '入點', 'In', '開始点'],
  out: ['出点', '出點', 'Out', '終了点'],
  now: ['用当前位置', '用目前位置', 'Use playhead', '現在位置'],
  end: ['到曲尾', '到曲尾', 'To end', '曲末まで'],
  reset: ['重置区间', '重設區間', 'Reset range', '範囲をリセット'],
  rangeHelp: ['从曲首连续预演到入点，保留物理状态。仅保存选中区间，不含出点。', '從曲首連續預演到入點，保留物理狀態。僅儲存選取區間，不含出點。', 'Simulates from the beginning to preserve physics. Only the selection is saved, excluding the out point.', '物理状態を保つため曲頭から開始点まで事前再生します。終了点の直前までを保存します。'],
  preroll: ['正在预演', '正在預演', 'Simulating', '事前再生中'],
  eta: ['预计剩余', '預計剩餘', 'Time left', '残り時間'],
  frames: ['帧', '影格', 'frames', 'フレーム'],
  badRange: ['入点须早于出点，区间须在曲内且至少包含一帧。', '入點須早於出點，區間須在曲內且至少包含一幀。', 'Choose a range within the track that contains at least one frame.', '曲内で 1 フレーム以上の範囲を選択してください。'],
  width: ['宽度', '寬度', 'Width', '幅'],
  height: ['高度', '高度', 'Height', '高さ'],
  custom: ['自定义宽高', '自訂寬高', 'Custom size', 'サイズ指定'],
  badSize: ['宽高须为 64 至 4096 的偶数，总像素不超过 4096 × 2160。', '寬高須為 64 至 4096 的偶數，總像素不超過 4096 × 2160。', 'Use even dimensions from 64 to 4096, up to 4096 × 2160 pixels in total.', '幅と高さは 64〜4096 の偶数、総画素数は 4096 × 2160 以下です。'],
  control: ['码率控制', '位元速率控制', 'Rate control', 'レート制御'],
  quality: ['画质优先', '畫質優先', 'Quality priority', '画質優先'],
  cbr: ['CBR · 固定码率', 'CBR · 固定位元速率', 'CBR · Constant bitrate', 'CBR · 固定ビットレート'],
  vbr: ['VBR · 可变码率', 'VBR · 可變位元速率', 'VBR · Variable bitrate', 'VBR · 可変ビットレート'],
  cq: ['CQ · 恒定质量', 'CQ · 固定品質', 'CQ · Constant quality', 'CQ · 固定品質'],
  rate: ['视频码率', '影片位元速率', 'Video bitrate', 'ビットレート'],
  average: ['平均码率', '平均位元速率', 'Average bitrate', '平均ビットレート'],
  peak: ['峰值码率', '峰值位元速率', 'Peak bitrate', '最大ビットレート'],
  badCq: ['CQ 须为 1 至 51 的整数。', 'CQ 須為 1 至 51 的整數。', 'CQ must be an integer from 1 to 51.', 'CQ は 1〜51 の整数です。'],
  badRate: ['视频码率须为 1 至 200 的整数。', '影片位元速率須為 1 至 200 的整數。', 'Use a whole number between 1 and 200 Mbps.', '1〜200 Mbps の整数を入力してください。'],
  badPeak: ['峰值须高于平均码率，最高 200 Mbps。', '峰值須高於平均位元速率，最高 200 Mbps。', 'Peak must exceed the average and be at most 200 Mbps.', '最大値は平均を超え、200 Mbps 以下にしてください。'],
  cqHelp: ['仅限 NVENC，数值越小越清晰。', '僅限 NVENC，數值越小越清晰。', 'NVENC only. Lower values improve quality.', 'NVENC 専用です。小さい値ほど高画質です。'],
  compact: ['省空间', '省空間', 'Compact', '省容量'],
  balanced: ['均衡', '均衡', 'Balanced', '標準'],
  detail: ['高画质', '高畫質', 'High quality', '高画質'],
}

export function captureLabel(lang: UiLanguage, key: keyof typeof copy) {
  return copy[key][{ 'zh-CN': 0, 'zh-TW': 1, en: 2, ja: 3 }[lang]]
}
