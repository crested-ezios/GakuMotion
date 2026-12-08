import { clsx, type ClassValue } from 'clsx'
import { extendTailwindMerge } from 'tailwind-merge'

const twMerge = extendTailwindMerge({
  extend: {
    classGroups: {
      'font-size': [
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
      ],
    },
  },
})

export function cn(...inputs: ClassValue[]) {
  return twMerge(clsx(inputs))
}
