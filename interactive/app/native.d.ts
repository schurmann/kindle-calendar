type CalendarDiagnostics = {
  localTime: string;
  localZone: string;
  awakeSeconds: number;
  screensaverInhibited: boolean;
  lastAttempt: number;
  nextSyncSeconds: number;
  syncError: string;
  syncInFlight: boolean;
  full: number;
  partial: number;
  lastWake: number;
  lastRefresh: number;
  refreshReason: string;
  changedWrites: number;
  refreshRegion: string;
};

declare const native: {
  readonly CLICKED: number;
  readonly LONG_PRESSED: number;
  readonly CLICKABLE: number;
  readonly SCROLLABLE: number;
  readonly DOT: number;
  on(object: LvObject, event: number, callback: (event: number) => void): void;
  canvas(parent: LvObject, width: number, height: number): LvObject;
  fillCanvas(canvas: LvObject, color: number): void;
  line(canvas: LvObject, x1: number, y1: number, x2: number, y2: number, width: number, color: number): void;
  font24(object: LvObject): void;
  titleFont(object: LvObject): void;
  wallTime(): string;
  quit(): void;
  readCache(): string | null;
  saveCache(json: string): boolean;
  remoteEnabled(): boolean;
  syncNow(): boolean;
  battery(): { percent: number; status: string } | null;
  diagnostics(): CalendarDiagnostics;
};
