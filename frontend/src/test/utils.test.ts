import { describe, expect, it } from 'vitest'
import { cn } from '@/lib/utils'

describe('cn twMerge safety', () => {
  it('preserves custom font sizes alongside text-* color utilities', () => {
    for (const sizeClass of [
      'text-micro',
      'text-xs',
      'text-sm',
      'text-base',
      'text-md',
      'text-lg',
      'text-title',
      'text-gaku-micro',
      'text-gaku-xs',
      'text-gaku-sm',
      'text-gaku-base',
      'text-gaku-md',
      'text-gaku-lg',
      'text-gaku-title',
    ]) {
      expect(cn(sizeClass, 'text-primary')).toBe(`${sizeClass} text-primary`)
      expect(cn('text-foreground', sizeClass)).toBe(`text-foreground ${sizeClass}`)
    }
    expect(cn('text-warning text-micro')).toBe('text-warning text-micro')
    expect(cn('bg-primary text-primary-foreground', 'text-title')).toBe('bg-primary text-primary-foreground text-title')
  })

  it('still resolves conflicting font-size utilities cleanly', () => {
    expect(cn('text-gaku-sm', 'text-gaku-lg')).toBe('text-gaku-lg')
    expect(cn('text-sm', 'text-gaku-md')).toBe('text-gaku-md')
    expect(cn('text-sm', 'text-title')).toBe('text-title')
  })
})
