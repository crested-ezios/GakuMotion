export const ACTOR_OFFSET_LIMIT_METERS = 256

export function deepEqual(left: unknown, right: unknown, normalizeNumber?: (n: number) => number): boolean {
  if (left === right) return true
  if (normalizeNumber && typeof left === 'number' && typeof right === 'number') {
    return normalizeNumber(left) === normalizeNumber(right)
  }
  if (typeof left !== 'object' || typeof right !== 'object' || left === null || right === null) return false
  if (Array.isArray(left) !== Array.isArray(right)) return false
  const leftKeys = Object.keys(left as Record<string, unknown>)
  const rightKeys = Object.keys(right as Record<string, unknown>)
  if (leftKeys.length !== rightKeys.length) return false
  for (const key of leftKeys) {
    if (!Object.prototype.hasOwnProperty.call(right, key)) return false
    if (!deepEqual((left as Record<string, unknown>)[key], (right as Record<string, unknown>)[key], normalizeNumber)) return false
  }
  return true
}

export function clamp(value: number, min: number, max: number): number {
  if (!Number.isFinite(value)) return min
  return Math.min(Math.max(value, min), max)
}
