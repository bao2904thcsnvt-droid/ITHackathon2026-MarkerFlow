export interface InputPiece {
  id: string;
  quantity: number;
  vertices?: [number, number][];
  radius?: number;
}

export interface MarkerInput {
  L: number;
  W: number;
  pieces: InputPiece[];
}

export interface PieceSummary {
  id: string;
  quantity: number;
  kind: 'polygon' | 'circle';
  radius: number | null;
  vertex_count: number;
  is_concave: boolean;
  area: number;
  width: number;
  height: number;
  vertices?: [number, number][];
}

export interface InputSummary {
  L: number;
  W: number;
  fabric_area: number;
  set_area: number;
  n_max: number;
  piece_types: number;
  total_pieces_per_set: number;
  has_circles: boolean;
  has_concave: boolean;
  pieces: PieceSummary[];
}

export interface Placement {
  set_id: number;
  piece_id: string;
  vertices?: [number, number][];
  center?: [number, number];
}

export interface MarkerOutput {
  placements: Placement[];
}

export interface CheckerError {
  code: string;
  set_ids: number[];
  piece_indices: number[];
  message: string;
  // null for sheet-level errors (INCOMPLETE_SET, UNKNOWN_PIECE_ID, INVALID_SCHEMA, ...)
  location: [number, number] | null;
}

export interface TightestGap {
  distance_mm: number;
  piece_a: number;
  piece_b: number;
  set_a: number;
  set_b: number;
  piece_id_a: string;
  piece_id_b: string;
  point_a: [number, number];
  point_b: [number, number];
  midpoint: [number, number];
}

export interface CheckResult {
  valid: boolean;
  n: number;
  raw_set_count: number;
  invalid_set_ids: number[];
  fabric_area: number;
  set_area: number;
  waste_area: number;
  utilization: number;
  min_clearance_mm: number | null;
  max_rigid_error_mm: number;
  errors: CheckerError[];
  tightest_gap?: TightestGap | null;
}

export interface SystemInfo {
  app: string;
  version: string;
  deployment_mode?: 'vercel' | 'local';
  solver_engine: string;
  solver_is_native: boolean;
  solver_path: string | null;
  checker_engine: string;
  checker_is_native: boolean;
  svg_engine: string;
  svg_is_native: boolean;
  cpu_count: number;
}

export interface SampleMeta {
  id: string;
  name: string;
  filename: string;
  group: string;
  L: number;
  W: number;
  piece_types: number;
  total_pieces_per_set: number;
  set_area: number;
  n_max: number;
  has_circles: boolean;
  has_concave: boolean;
}

export interface MetaEventData {
  job_id: string;
  status: string;
  engine: string;
  engine_is_native: boolean;
  label: string;
  strategy: SolverStrategy;
  rotation_mode: RotationMode;
  time_limit: number;
  threads: number;
  seed: number;
  summary: InputSummary;
}

export interface ProgressEventData {
  ts_ms: number;
  stage: string;
  n: number;
  waste_area: number;
  utilization: number;
  is_final: boolean;
}

export interface LayoutEventData {
  n: number;
  ts_ms: number;
  waste_area: number;
  utilization: number;
  placements: Placement[];
}

export interface CompleteEventData {
  job_id: string;
  status: 'completed' | 'stopped' | 'error';
  elapsed_ms: number;
  engine: string;
  // null when identical to the last "layout" event (large layouts are sent only once)
  placements: Placement[] | null;
  placements_in_last_layout?: boolean;
  check_result: CheckResult | null;
  error_message: string | null;
}

export type SolverStrategy = 'auto' | 'fast' | 'block' | 'gls';
export type RotationMode = 'free' | 'ortho90';
export type ColorMode = 'set' | 'piece';
export type GridSpacing = 0 | 100 | 500;
export type WorkspaceMode = 'optimize' | 'verify';

export interface RunHistoryItem {
  id: string;
  timestamp: string;
  label: string;
  sampleId: string | null;
  strategy: SolverStrategy;
  rotationMode?: RotationMode;
  timeLimit: number;
  threads: number;
  seed: number;
  engine: string;
  status: 'completed' | 'stopped' | 'error';
  elapsedMs: number;
  inputData: MarkerInput;
  summary: InputSummary;
  placements: Placement[];
  checkResult: CheckResult | null;
  progress: ProgressEventData[];
}

export interface InspectedPlacement {
  index: number;
  setId: number;
  pieceId: string;
  kind: 'circle' | 'polygon';
  vertexCount: number;
  radius: number | null;
  area: number;
  centroid: [number, number];
  bbox: [number, number, number, number];
  isConcave: boolean;
  isInvalidSet: boolean;
}
