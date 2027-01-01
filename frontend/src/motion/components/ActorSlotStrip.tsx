import * as React from 'react'
import { RiAddLine, RiArrowLeftSLine, RiArrowRightSLine, RiUser3Line } from '@remixicon/react'
import { Button } from '@/components/ui/button'
import { cn } from '@/lib/utils'
import { t } from '../i18n'
import { motionStore, useMotionLanguage, useMotionStore } from '../store'

const CARD_WIDTH_PX = 136
const CARD_GAP_PX = 8

export function ActorSlotStrip() {
  const lang = useMotionLanguage()
  const stopped = useMotionStore(s => s.player.state === 'stopped')
  const formation = useMotionStore((state) => state.formation)
  const portraitCache = useMotionStore((state) => state.portraitCache)
  const capabilities = useMotionStore((state) => state.capabilities)
  const slots = formation.slots

  const viewportRef = React.useRef<HTMLDivElement>(null)
  const cardRefs = React.useRef<Map<number, HTMLDivElement>>(new Map())
  const dragCleanupRef = React.useRef<(() => void) | null>(null)
  const suppressClickRef = React.useRef(false)
  const suppressTimerRef = React.useRef<ReturnType<typeof setTimeout> | null>(null)
  const [viewportWidth, setViewportWidth] = React.useState(0)
  const [windowStart, setWindowStart] = React.useState(0)
  const [dragOverSlot, setDragOverSlot] = React.useState<number | null>(null)
  const [draggingSlot, setDraggingSlot] = React.useState<number | null>(null)

  const measureViewport = React.useCallback((overrideWidth?: number) => {
    const el = viewportRef.current
    if (!el) return
    const measured =
      typeof overrideWidth === 'number' && overrideWidth > 0
        ? overrideWidth
        : el.clientWidth || el.getBoundingClientRect().width
    if (measured > 0) {
      setViewportWidth(measured)
    }
  }, [])

  React.useLayoutEffect(() => {
    measureViewport()
    const el = viewportRef.current
    const onResize = () => measureViewport()
    window.addEventListener('resize', onResize)
    let observer: ResizeObserver | null = null
    if (el && typeof ResizeObserver !== 'undefined') {
      observer = new ResizeObserver((entries) => {
        const entryWidth = entries[0]?.contentRect?.width
        measureViewport(entryWidth)
      })
      observer.observe(el)
    }
    return () => {
      window.removeEventListener('resize', onResize)
      observer?.disconnect()
    }
  }, [measureViewport, slots.length])

  // Fit whole cards on narrow panels. Paging and dragging share the same geometry.
  const columns = Math.max(1, Math.floor((viewportWidth + CARD_GAP_PX) / (108 + CARD_GAP_PX)))
  const cardWidth = viewportWidth > 0
    ? Math.min(CARD_WIDTH_PX, Math.floor((viewportWidth + CARD_GAP_PX) / columns) - CARD_GAP_PX)
    : CARD_WIDTH_PX
  const cardStep = cardWidth + CARD_GAP_PX
  const visibleCount =
    viewportWidth > 0
      ? Math.max(1, Math.floor((viewportWidth + CARD_GAP_PX) / cardStep))
      : Math.max(1, slots.length)
  const maxStart = Math.max(0, slots.length - visibleCount)
  const clampedStart = Math.min(Math.max(0, windowStart), maxStart)

  React.useEffect(() => {
    if (windowStart > maxStart) {
      setWindowStart(maxStart)
    }
  }, [maxStart, windowStart])

  React.useEffect(() => {
    const sel = formation.selectedSlotIndex
    setWindowStart((prev) => {
      const safePrev = Math.min(Math.max(0, prev), maxStart)
      if (sel < safePrev) return sel
      if (sel >= safePrev + visibleCount) return Math.min(maxStart, sel - visibleCount + 1)
      return safePrev
    })
  }, [formation.selectedSlotIndex, maxStart, visibleCount])

  React.useEffect(() => {
    for (const slot of slots) {
      if (slot.occupied && slot.character) {
        void motionStore.ensureActorPortrait(slot.character)
      }
    }
  }, [slots, capabilities])

  React.useEffect(() => {
    return () => {
      dragCleanupRef.current?.()
      if (suppressTimerRef.current !== null) {
        clearTimeout(suppressTimerRef.current)
        suppressTimerRef.current = null
      }
    }
  }, [])

  const hitTestSlot = React.useCallback(
    (clientX: number, clientY: number, target: EventTarget | null): number | null => {
      const vp = viewportRef.current
      const vpRect = vp?.getBoundingClientRect()
      if (
        vpRect &&
        vpRect.width > 0 &&
        vpRect.height > 0 &&
        (clientX < vpRect.left || clientX > vpRect.right || clientY < vpRect.top || clientY > vpRect.bottom)
      ) {
        return null
      }

      let hasMeasuredCard = false
      for (const [slotIdx, el] of cardRefs.current.entries()) {
        const rect = el.getBoundingClientRect()
        if (rect.width > 0 && rect.height > 0) {
          hasMeasuredCard = true
          if (
            clientX >= rect.left &&
            clientX <= rect.right &&
            clientY >= rect.top &&
            clientY <= rect.bottom
          ) {
            return slotIdx
          }
        }
      }
      if (hasMeasuredCard) return null

      if (typeof document.elementsFromPoint === 'function') {
        for (const hitEl of document.elementsFromPoint(clientX, clientY)) {
          const card = (hitEl as HTMLElement).closest?.('[data-slot-index]') as HTMLElement | null
          if (card && (!vp || vp.contains(card))) {
            const parsed = Number(card.dataset.slotIndex)
            if (Number.isInteger(parsed)) return parsed
          }
        }
        return null
      }

      if (target instanceof Element) {
        const card = target.closest('[data-slot-index]') as HTMLElement | null
        if (card && (!vp || vp.contains(card))) {
          const parsed = Number(card.dataset.slotIndex)
          if (Number.isInteger(parsed)) return parsed
        }
      }
      return null
    },
    [],
  )

  const scheduleClickUnsuppress = React.useCallback(() => {
    suppressClickRef.current = true
    if (suppressTimerRef.current !== null) clearTimeout(suppressTimerRef.current)
    suppressTimerRef.current = setTimeout(() => {
      suppressClickRef.current = false
      suppressTimerRef.current = null
    }, 0)
  }, [])

  const startCardPointerDrag = React.useCallback(
    (event: React.PointerEvent<HTMLDivElement>, fromSlot: number, occupied: boolean) => {
      if (!occupied || event.button !== 0 || !capabilities.includes('formation.swapSlots')) return
      dragCleanupRef.current?.()

      const startX = event.clientX
      const startY = event.clientY
      let moved = false
      const source = cardRefs.current.get(fromSlot)
      if (!source) return
      const bounds = source.getBoundingClientRect()
      let ghost: HTMLElement | null = null
      const settle = (index: number) => {
        if (!ghost) return
        const el = ghost
        ghost = null
        const to = cardRefs.current.get(index)?.getBoundingClientRect() ?? bounds
        const cur = el.getBoundingClientRect()
        if (!el.animate || window.matchMedia?.('(prefers-reduced-motion: reduce)').matches) { el.remove(); return }
        const animation = el.animate([
          { transform: el.style.transform, opacity: 1 },
          { transform: 'translate3d(' + (to.left-bounds.left) + 'px,' + (to.top-bounds.top) + 'px,0)', opacity: 0.3 }
        ], { duration: Math.min(240,140+Math.abs(to.left-cur.left)/4), easing: 'ease-out' })
        animation.onfinish = animation.oncancel = () => el.remove()
        if (index!==fromSlot) source.animate([{ transform:'translateX('+(to.left-bounds.left)+'px)',opacity:0.3 },{transform:'translateX(0)',opacity:1}],{duration:225,easing:'ease-out'})
      }

      const cleanup = () => {
        window.removeEventListener('pointermove', onPointerMove)
        window.removeEventListener('pointerup', onPointerUp)
        window.removeEventListener('pointercancel', onCancel)
        window.removeEventListener('blur', onCancel)
        settle(fromSlot)
        document.body.style.cursor = ''
        setDraggingSlot(null)
        setDragOverSlot(null)
        if (dragCleanupRef.current === cleanup) {
          dragCleanupRef.current = null
        }
      }

      const onPointerMove = (moveEvent: PointerEvent) => {
        if (moveEvent.pointerId !== event.pointerId) return
        const dx = moveEvent.clientX - startX
        const dy = moveEvent.clientY - startY
        if (!moved) {
          if (Math.hypot(dx, dy) < 5) return
          moved = true
          ghost = source.cloneNode(true) as HTMLElement
          for (const key of ['data-testid','data-slot-index','tabindex','role']) ghost.removeAttribute(key)
          ghost.setAttribute('aria-hidden','true')
          ghost.classList.add('actor-ghost')
          Object.assign(ghost.style,{left:bounds.left+'px',top:bounds.top+'px',width:bounds.width+'px',height:bounds.height+'px'})
          document.body.append(ghost)
          setDraggingSlot(fromSlot)
          document.body.style.cursor = 'grabbing'
        }
        if (ghost) ghost.style.transform = 'translate3d('+dx+'px,'+dy+'px,0) scale(1.045)'
        const hit = hitTestSlot(moveEvent.clientX, moveEvent.clientY, moveEvent.target)
        setDragOverSlot(hit)
      }

      const onPointerUp = (upEvent: PointerEvent) => {
        if (upEvent.pointerId !== event.pointerId) return
        const wasMoved = moved
        const targetSlot = wasMoved
          ? hitTestSlot(upEvent.clientX, upEvent.clientY, upEvent.target)
          : null
        settle(targetSlot ?? fromSlot)
        cleanup()
        if (wasMoved) {
          scheduleClickUnsuppress()
          if (targetSlot !== null && targetSlot !== fromSlot) {
            void motionStore.swapFormationSlots(fromSlot, targetSlot).then(() => {
              if (!motionStore.getState().actionError) return motionStore.selectFormationSlot(targetSlot)
            })
          }
        }
      }

      const onCancel = () => {
        const wasMoved = moved
        cleanup()
        if (wasMoved) scheduleClickUnsuppress()
      }

      dragCleanupRef.current = cleanup
      window.addEventListener('pointermove', onPointerMove)
      window.addEventListener('pointerup', onPointerUp)
      window.addEventListener('pointercancel', onCancel)
      window.addEventListener('blur', onCancel)
    },
    [hitTestSlot, scheduleClickUnsuppress, capabilities],
  )

  const canSelect = capabilities.includes('formation.selectSlot')
  const prevDisabled = clampedStart <= 0
  const nextDisabled = clampedStart >= maxStart

  return (
    <div className="flex items-center gap-2" data-testid="actor-slot-strip">
      <Button
        type="button"
        variant="outline"
        size="icon"
        className="size-9 shrink-0 rounded-md"
        aria-label={t(lang, 'motion.prevSlotAria')}
        disabled={prevDisabled}
        onClick={() => setWindowStart((prev) => Math.max(0, prev - 1))}
      >
        <RiArrowLeftSLine className="size-5" />
      </Button>

      <div
        ref={viewportRef}
        data-testid="actor-slot-strip-viewport"
        className="min-w-0 flex-1 overflow-hidden py-1"
      >
        <div
          className="flex items-stretch transition-transform duration-200 ease-out"
          style={{ gap: CARD_GAP_PX, transform: `translateX(-${clampedStart * cardStep}px)` }}
        >
          {slots.map((slot) => {
            const selected = slot.slotIndex === formation.selectedSlotIndex
            const charKey = slot.character.trim().toLowerCase()
            const portraitUri = import.meta.env.MODE !== 'preview' && charKey ? portraitCache[charKey] ?? null : null
            const actorName = slot.shortName || slot.displayName || (slot.character ? slot.character : t(lang, 'app.unnamedActor'))
            const slotTitle = t(lang, 'import.slotName', { slot: slot.slotIndex + 1 })
            const isDragTarget = dragOverSlot === slot.slotIndex && draggingSlot !== slot.slotIndex

            return (
              <div
                key={slot.slotIndex}
                ref={(el) => {
                  if (el) cardRefs.current.set(slot.slotIndex, el)
                  else cardRefs.current.delete(slot.slotIndex)
                }}
                role="button"
                tabIndex={0}
                aria-pressed={selected}
                aria-label={`${slotTitle} ${slot.occupied ? actorName : t(lang, 'app.emptySlot')}`}
                data-testid={`actor-slot-card-${slot.slotIndex}`}
                data-slot-index={slot.slotIndex}
                onPointerDown={(event) => startCardPointerDrag(event, slot.slotIndex, slot.occupied)}
                onClick={() => {
                  if (suppressClickRef.current) {
                    suppressClickRef.current = false
                    if (suppressTimerRef.current !== null) {
                      clearTimeout(suppressTimerRef.current)
                      suppressTimerRef.current = null
                    }
                    return
                  }
                  if (canSelect) void motionStore.selectFormationSlot(slot.slotIndex, true)
                }}
                onKeyDown={(event) => {
                  if ((event.key === 'Enter' || event.key === ' ') && canSelect) {
                    event.preventDefault()
                    void motionStore.selectFormationSlot(slot.slotIndex, true)
                  }
                }}
                style={{ touchAction: "none", width: `${cardWidth}px` }}
                className={cn(
                  'group relative flex shrink-0 select-none flex-col overflow-hidden rounded-lg border transition-all focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-ring',
                  !slot.occupied ? 'border-dashed' : 'border-solid',
                  slot.occupied
                    ? cn('bg-card', draggingSlot !== null ? 'cursor-grabbing' : 'cursor-grab')
                    : 'cursor-pointer bg-muted/25 hover:bg-muted/40',
                  selected
                    ? 'border-border bg-primary/10'
                    : 'border-border hover:bg-muted/60',
                  isDragTarget && 'bg-primary/20',
                )}
              >
                {/* Header bar with slot label & overflow badge */}
                <div className="flex items-center justify-between gap-1 border-b border-border/50 bg-muted/35 px-2 py-1">
                  <span
                    className={cn(
                      'text-xs font-semibold tabular-nums',
                      selected ? 'text-primary' : 'text-foreground',
                    )}
                  >
                    {slotTitle}
                  </span>
                  {slot.occupied && (
                    <span className={cn('truncate rounded px-1 py-0.5 text-micro font-medium leading-none',
                      !stopped && slot.hasTrackMotion ? 'bg-primary/10 text-primary' : 'bg-muted text-muted-foreground')}>
                      {t(lang, !stopped && slot.hasTrackMotion ? 'motion.boundTrack' : 'motion.freeSlot')}
                    </span>
                  )}
                </div>

                {/* Portrait / translucent '+' empty slot */}
                <div className="relative flex h-16 w-full items-center justify-center overflow-hidden bg-muted/30">
                  {slot.occupied ? (
                    portraitUri ? (
                      <img
                        src={portraitUri}
                        alt={actorName}
                        className="h-full w-full object-contain object-center"
                        draggable={false}
                      />
                    ) : (
                      <div className="flex flex-col items-center justify-center gap-1 text-muted-foreground">
                        <div className="flex size-10 items-center justify-center rounded-full border border-border/70 bg-background/80">
                          {import.meta.env.MODE === 'preview' ? <span className="actor-monogram" style={{background:['#974d6a','#325995','#5b508a','#13776f'][Number(slot.actorToken)%4]}}>{actorName.slice(0,1)}</span> : <RiUser3Line className="size-5 text-primary/70" />}
                        </div>
                      </div>
                    )
                  ) : (
                    <div className="flex flex-col items-center justify-center gap-1 text-muted-foreground/75">
                      <RiAddLine className="size-7" />
                      <span className="text-micro">{t(lang, 'app.emptySlot')}</span>
                    </div>
                  )}
                </div>

                {/* Character name footer */}
                <div className="border-t border-border/40 bg-card/90 px-2 py-1.5 text-center">
                  <span className="block truncate text-xs font-medium text-foreground">
                    {slot.occupied ? actorName : t(lang, 'app.waitingActor')}
                  </span>
                  {slot.occupied && <div id={`gm-visibility-${slot.actorToken}`} />}
                </div>
              </div>
            )
          })}
        </div>
      </div>

      <Button
        type="button"
        variant="outline"
        size="icon"
        className="size-9 shrink-0 rounded-md"
        aria-label={t(lang, 'motion.nextSlotAria')}
        disabled={nextDisabled}
        onClick={() => setWindowStart((prev) => Math.min(maxStart, prev + 1))}
      >
        <RiArrowRightSLine className="size-5" />
      </Button>
    </div>
  )
}
