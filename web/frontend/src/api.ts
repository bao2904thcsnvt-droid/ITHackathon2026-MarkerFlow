import type {
  CheckResult,
  CompleteEventData,
  InputSummary,
  LayoutEventData,
  MarkerInput,
  MarkerOutput,
  MetaEventData,
  ProgressEventData,
  RotationMode,
  SampleMeta,
  SolverStrategy,
  SystemInfo,
} from './types';

async function handleJson<T>(res: Response): Promise<T> {
  if (!res.ok) {
    let msg = `HTTP ${res.status}`;
    try {
      const body = await res.json();
      if (body?.detail) msg = String(body.detail);
    } catch {
      // ignore
    }
    throw new Error(msg);
  }
  return res.json() as Promise<T>;
}

export async function fetchSystemInfo(): Promise<SystemInfo> {
  const res = await fetch('/api/system');
  return handleJson<SystemInfo>(res);
}

export async function fetchSamples(q?: string, trainLimit = 30): Promise<{ samples: SampleMeta[]; train_total: number }> {
  const params = new URLSearchParams();
  if (q && q.trim()) params.set('q', q.trim());
  params.set('train_limit', String(trainLimit));
  const res = await fetch(`/api/samples?${params.toString()}`);
  return handleJson(res);
}

export async function fetchSampleDetail(sampleId: string): Promise<{
  sample_id: string;
  name: string;
  filename: string;
  input_data: MarkerInput;
  summary: InputSummary;
}> {
  const res = await fetch(`/api/samples/${encodeURI(sampleId)}`);
  return handleJson(res);
}

export async function inspectInputFile(file: File): Promise<{
  filename: string;
  input_data: MarkerInput;
  summary: InputSummary;
}> {
  const fd = new FormData();
  fd.append('file', file);
  const res = await fetch('/api/inspect-input', { method: 'POST', body: fd });
  return handleJson(res);
}

export interface SolveStreamHandlers {
  onMeta?: (data: MetaEventData) => void;
  onProgress?: (data: ProgressEventData) => void;
  onLayout?: (data: LayoutEventData) => void;
  onComplete?: (data: CompleteEventData) => void;
  onError?: (message: string) => void;
}

export async function streamSolverJob(
  params: {
    sample_id?: string | null;
    input_data?: MarkerInput;
    label?: string;
    time_limit: number;
    threads: number;
    strategy: SolverStrategy;
    rotation_mode?: RotationMode;
    seed: number;
  },
  handlers: SolveStreamHandlers,
  signal?: AbortSignal,
): Promise<void> {
  const res = await fetch('/api/solve-stream', {
    method: 'POST',
    headers: {
      'Content-Type': 'application/json',
      Accept: 'text/event-stream',
    },
    body: JSON.stringify(params),
    signal,
  });

  if (!res.ok) {
    let msg = `HTTP ${res.status}`;
    try {
      const body = await res.json();
      if (body?.detail) msg = String(body.detail);
    } catch {
      // ignore
    }
    throw new Error(msg);
  }

  if (!res.body) {
    throw new Error('Streaming response body unavailable.');
  }

  const reader = res.body.getReader();
  const decoder = new TextDecoder('utf-8');
  let buffer = '';

  const dispatchBlock = (rawBlock: string) => {
    const lines = rawBlock.split('\n');
    let eventName = 'message';
    const dataLines: string[] = [];
    for (const rawLine of lines) {
      const line = rawLine.replace(/\r$/, '');
      if (!line || line.startsWith(':')) continue;
      if (line.startsWith('event:')) {
        eventName = line.slice(6).trim();
      } else if (line.startsWith('data:')) {
        dataLines.push(line.slice(5).trimStart());
      }
    }
    if (dataLines.length === 0) return;
    const rawData = dataLines.join('\n');
    try {
      const parsed = JSON.parse(rawData);
      if (eventName === 'meta') handlers.onMeta?.(parsed as MetaEventData);
      else if (eventName === 'progress') handlers.onProgress?.(parsed as ProgressEventData);
      else if (eventName === 'layout') handlers.onLayout?.(parsed as LayoutEventData);
      else if (eventName === 'complete') handlers.onComplete?.(parsed as CompleteEventData);
      else if (eventName === 'error') handlers.onError?.(String(parsed?.message ?? 'Solver stream error'));
    } catch {
      // ignore malformed chunk
    }
  };

  try {
    while (true) {
      const { value, done } = await reader.read();
      if (value) {
        buffer += decoder.decode(value, { stream: !done });
        // Normalize CRLF to LF for robust SSE boundary detection
        buffer = buffer.replace(/\r\n/g, '\n');
        let sepIdx = buffer.indexOf('\n\n');
        while (sepIdx !== -1) {
          const block = buffer.slice(0, sepIdx);
          buffer = buffer.slice(sepIdx + 2);
          if (block.trim()) dispatchBlock(block);
          sepIdx = buffer.indexOf('\n\n');
        }
      }
      if (done) {
        buffer += decoder.decode();
        if (buffer.trim()) dispatchBlock(buffer.replace(/\r\n/g, '\n'));
        break;
      }
    }
  } finally {
    try {
      reader.releaseLock();
    } catch {
      // ignore
    }
  }
}

export async function startSolverJob(params: {
  sample_id?: string | null;
  input_data?: MarkerInput;
  label?: string;
  time_limit: number;
  threads: number;
  strategy: SolverStrategy;
  rotation_mode?: RotationMode;
  seed: number;
}): Promise<{
  job_id: string;
  status: string;
  engine: string;
  engine_is_native: boolean;
  label: string;
  summary: InputSummary;
}> {
  const res = await fetch('/api/jobs', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(params),
  });
  return handleJson(res);
}

export async function stopSolverJob(jobId: string): Promise<{
  job_id: string;
  status: string;
  elapsed_ms: number;
  check_result: CheckResult | null;
}> {
  const res = await fetch(`/api/jobs/${encodeURIComponent(jobId)}/stop`, { method: 'POST' });
  return handleJson(res);
}

export async function verifyFiles(
  inputFile: File,
  outputFile: File,
  rotationMode: RotationMode = 'free',
): Promise<{
  input_data: MarkerInput;
  output_data: MarkerOutput;
  summary: InputSummary;
  check_result: CheckResult;
  checker_engine: string;
}> {
  const fd = new FormData();
  fd.append('input_file', inputFile);
  fd.append('output_file', outputFile);
  fd.append('rotation_mode', rotationMode); // BUG-09: ortho90 is checked for uploaded files too
  const res = await fetch('/api/verify', { method: 'POST', body: fd });
  return handleJson(res);
}

export async function verifyPayloads(
  inputData: MarkerInput,
  outputData: MarkerOutput,
  rotationMode: RotationMode = 'free',
): Promise<{
  input_data: MarkerInput;
  output_data: MarkerOutput;
  summary: InputSummary;
  check_result: CheckResult;
  checker_engine: string;
}> {
  const res = await fetch('/api/verify', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({
      input_data: inputData,
      output_data: outputData,
      rotation_mode: rotationMode,
    }),
  });
  return handleJson(res);
}

export async function fetchBrokenDemo(): Promise<{
  input_data: MarkerInput;
  output_data: MarkerOutput;
  summary: InputSummary;
  check_result: CheckResult;
  checker_engine: string;
}> {
  const res = await fetch('/api/verify/demo-broken');
  return handleJson(res);
}

export async function downloadCustomSvg(
  inputData: MarkerInput,
  outputData: MarkerOutput,
  checkResult: CheckResult | null,
  filename = 'markerflow_export.svg',
): Promise<void> {
  const res = await fetch('/api/export/svg', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({
      input_data: inputData,
      output_data: outputData,
      check_result: checkResult,
    }),
  });
  if (!res.ok) throw new Error(`SVG export failed (${res.status})`);
  const blob = await res.blob();
  triggerBlobDownload(blob, filename);
}

export function triggerBlobDownload(blob: Blob, filename: string): void {
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}
