import type { GcodeActiveInfo } from "./api"

export function activeErrorText(active: GcodeActiveInfo | null | undefined): string | null {
  if (!active?.error) {
    return null
  }
  return active.errorLine > 0 ? `line ${active.errorLine}: ${active.error}` : active.error
}
