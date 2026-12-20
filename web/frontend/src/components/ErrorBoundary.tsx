import React from 'react';

interface State {
  error: Error | null;
}

/** Last-resort guard (BUG-01): a render crash shows a recover screen instead of a blank page. */
export default class ErrorBoundary extends React.Component<{ children: React.ReactNode }, State> {
  state: State = { error: null };

  static getDerivedStateFromError(error: Error): State {
    return { error };
  }

  componentDidCatch(error: Error, info: React.ErrorInfo) {
    console.error('MarkerFlow UI crashed:', error, info.componentStack);
  }

  render() {
    if (!this.state.error) return this.props.children;
    return (
      <div className="min-h-screen flex items-center justify-center bg-slate-950 text-slate-100 p-6">
        <div className="max-w-lg w-full rounded-xl border border-rose-500/40 bg-slate-900 p-6 space-y-4">
          <h1 className="text-lg font-semibold text-rose-300">Something went wrong in the viewer</h1>
          <p className="text-sm text-slate-300">
            Your files were not changed. Reset the view to continue, or reload the page.
          </p>
          <pre className="text-xs text-slate-400 whitespace-pre-wrap break-words max-h-40 overflow-auto">
            {this.state.error.message}
          </pre>
          <div className="flex gap-2">
            <button
              type="button"
              className="px-3 py-1.5 rounded-md bg-sky-600 hover:bg-sky-500 text-sm font-medium"
              onClick={() => this.setState({ error: null })}
            >
              Reset view
            </button>
            <button
              type="button"
              className="px-3 py-1.5 rounded-md border border-slate-600 hover:bg-slate-800 text-sm"
              onClick={() => window.location.reload()}
            >
              Reload page
            </button>
          </div>
        </div>
      </div>
    );
  }
}
