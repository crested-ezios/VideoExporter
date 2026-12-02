import { clsx, type ClassValue } from 'clsx'
import { extendTailwindMerge } from 'tailwind-merge'

const twMerge = extendTailwindMerge({
  extend: {
    classGroups: {
      'font-size': [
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
