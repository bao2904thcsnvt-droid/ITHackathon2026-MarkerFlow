import type {
  CheckResult,
  InputSummary,
  MarkerInput,
  MarkerOutput,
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

export async function verifyFiles(inputFile: File, outputFile: File): Promise<{
  input_data: MarkerInput;
  output_data: MarkerOutput;
  summary: InputSummary;
  check_result: CheckResult;
  checker_engine: string;
}> {
  const fd = new FormData();
  fd.append('input_file', inputFile);
  fd.append('output_file', outputFile);
  const res = await fetch('/api/verify', { method: 'POST', body: fd });
  return handleJson(res);
}

export async function verifyPayloads(inputData: MarkerInput, outputData: MarkerOutput): Promise<{
  input_data: MarkerInput;
  output_data: MarkerOutput;
  summary: InputSummary;
  check_result: CheckResult;
  checker_engine: string;
}> {
  const res = await fetch('/api/verify', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ input_data: inputData, output_data: outputData }),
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
