// Bone dictionary (GkBoneOverride.hpp / GkGuiTabBone.hpp, 51 editable
// humanoid bones in six groups; hid 21..23 are not exposed by the reference).

export interface BoneDef {
  hid: number
  name: string
  labelZh: string
}

export interface BoneGroup {
  key: 'torso' | 'headNeck' | 'arms' | 'legs' | 'leftFingers' | 'rightFingers'
  title: string
  bones: BoneDef[]
}

export const BONE_GROUPS: BoneGroup[] = [
  {
    key: 'torso',
    title: '躯干',
    bones: [
      { hid: 0, name: 'Hips', labelZh: '骨盆' },
      { hid: 7, name: 'Spine', labelZh: '脊柱' },
      { hid: 8, name: 'Chest', labelZh: '胸腔' },
    ],
  },
  {
    key: 'headNeck',
    title: '头颈',
    bones: [
      { hid: 9, name: 'Neck', labelZh: '颈部' },
      { hid: 10, name: 'Head', labelZh: '头部' },
    ],
  },
  {
    key: 'arms',
    title: '上肢双臂',
    bones: [
      { hid: 11, name: 'LeftShoulder', labelZh: '左肩' },
      { hid: 12, name: 'RightShoulder', labelZh: '右肩' },
      { hid: 13, name: 'LeftUpperArm', labelZh: '左上臂' },
      { hid: 14, name: 'RightUpperArm', labelZh: '右上臂' },
      { hid: 15, name: 'LeftLowerArm', labelZh: '左小臂' },
      { hid: 16, name: 'RightLowerArm', labelZh: '右小臂' },
      { hid: 17, name: 'LeftHand', labelZh: '左手' },
      { hid: 18, name: 'RightHand', labelZh: '右手' },
    ],
  },
  {
    key: 'legs',
    title: '下肢双腿',
    bones: [
      { hid: 1, name: 'LeftUpperLeg', labelZh: '左大腿' },
      { hid: 2, name: 'RightUpperLeg', labelZh: '右大腿' },
      { hid: 3, name: 'LeftLowerLeg', labelZh: '左小腿' },
      { hid: 4, name: 'RightLowerLeg', labelZh: '右小腿' },
      { hid: 5, name: 'LeftFoot', labelZh: '左足踝' },
      { hid: 6, name: 'RightFoot', labelZh: '右足踝' },
      { hid: 19, name: 'LeftToes', labelZh: '左脚趾' },
      { hid: 20, name: 'RightToes', labelZh: '右脚趾' },
    ],
  },
  {
    key: 'leftFingers',
    title: '左手手指',
    bones: [
      { hid: 24, name: 'LeftThumbProximal', labelZh: '左拇指根' },
      { hid: 25, name: 'LeftThumbIntermediate', labelZh: '左拇指中' },
      { hid: 26, name: 'LeftThumbDistal', labelZh: '左拇指尖' },
      { hid: 27, name: 'LeftIndexProximal', labelZh: '左食指根' },
      { hid: 28, name: 'LeftIndexIntermediate', labelZh: '左食指中' },
      { hid: 29, name: 'LeftIndexDistal', labelZh: '左食指尖' },
      { hid: 30, name: 'LeftMiddleProximal', labelZh: '左中指根' },
      { hid: 31, name: 'LeftMiddleIntermediate', labelZh: '左中指中' },
      { hid: 32, name: 'LeftMiddleDistal', labelZh: '左中指尖' },
      { hid: 33, name: 'LeftRingProximal', labelZh: '左无名根' },
      { hid: 34, name: 'LeftRingIntermediate', labelZh: '左无名中' },
      { hid: 35, name: 'LeftRingDistal', labelZh: '左无名尖' },
      { hid: 36, name: 'LeftLittleProximal', labelZh: '左小指根' },
      { hid: 37, name: 'LeftLittleIntermediate', labelZh: '左小指中' },
      { hid: 38, name: 'LeftLittleDistal', labelZh: '左小指尖' },
    ],
  },
  {
    key: 'rightFingers',
    title: '右手手指',
    bones: [
      { hid: 39, name: 'RightThumbProximal', labelZh: '右拇指根' },
      { hid: 40, name: 'RightThumbIntermediate', labelZh: '右拇指中' },
      { hid: 41, name: 'RightThumbDistal', labelZh: '右拇指尖' },
      { hid: 42, name: 'RightIndexProximal', labelZh: '右食指根' },
      { hid: 43, name: 'RightIndexIntermediate', labelZh: '右食指中' },
      { hid: 44, name: 'RightIndexDistal', labelZh: '右食指尖' },
      { hid: 45, name: 'RightMiddleProximal', labelZh: '右中指根' },
      { hid: 46, name: 'RightMiddleIntermediate', labelZh: '右中指中' },
      { hid: 47, name: 'RightMiddleDistal', labelZh: '右中指尖' },
      { hid: 48, name: 'RightRingProximal', labelZh: '右无名根' },
      { hid: 49, name: 'RightRingIntermediate', labelZh: '右无名中' },
      { hid: 50, name: 'RightRingDistal', labelZh: '右无名尖' },
      { hid: 51, name: 'RightLittleProximal', labelZh: '右小指根' },
      { hid: 52, name: 'RightLittleIntermediate', labelZh: '右小指中' },
      { hid: 53, name: 'RightLittleDistal', labelZh: '右小指尖' },
    ],
  },
]

export const ALL_BONES: BoneDef[] = BONE_GROUPS.flatMap((group) => group.bones)

export function boneNameByHid(hid: number): string {
  return ALL_BONES.find((bone) => bone.hid === hid)?.name ?? ''
}

export function symmetricalHid(hid: number): number {
  const pairs: Record<number, number> = {
    11: 12, 12: 11, 13: 14, 14: 13, 15: 16, 16: 15, 17: 18, 18: 17,
    1: 2, 2: 1, 3: 4, 4: 3, 5: 6, 6: 5, 19: 20, 20: 19,
  }
  if (hid in pairs) return pairs[hid]
  if (hid >= 24 && hid <= 38) return hid + 15
  if (hid >= 39 && hid <= 53) return hid - 15
  return -1
}
