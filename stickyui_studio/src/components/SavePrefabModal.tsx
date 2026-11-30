import React, { useState } from 'react';
import { PackagePlus, X } from 'lucide-react';
import { ZH_TW } from '../i18n/zhTw';

interface SavePrefabModalProps {
  open: boolean;
  selectedCount: number;
  onClose: () => void;
  onSave: (name: string) => void;
}

export const SavePrefabModal: React.FC<SavePrefabModalProps> = ({
  open,
  selectedCount,
  onClose,
  onSave,
}) => {
  const [name, setName] = useState('');

  if (!open) return null;

  const handleSubmit = (e: React.FormEvent) => {
    e.preventDefault();
    if (!name.trim()) return;
    onSave(name.trim());
    setName('');
    onClose();
  };

  return (
    <div
      role="dialog"
      aria-modal="true"
      aria-label={ZH_TW.prefabModal.title}
      className="fixed inset-0 z-50 bg-slate-900/45 backdrop-blur-[1px] flex items-center justify-center p-4"
    >
      <form
        onSubmit={handleSubmit}
        className="bg-white border border-slate-200 rounded-xl shadow-xl w-full max-w-[400px] p-5 space-y-4"
      >
        <div className="flex items-center justify-between">
          <div className="flex items-center gap-2">
            <PackagePlus size={18} className="text-blue-700" />
            <h2 className="text-sm font-extrabold text-slate-900">{ZH_TW.prefabModal.title}</h2>
          </div>
          <button
            type="button"
            onClick={onClose}
            aria-label={ZH_TW.prefabModal.cancel}
            className="p-1 text-slate-400 hover:text-slate-800 rounded"
          >
            <X size={16} />
          </button>
        </div>

        <p className="text-xs text-slate-600 leading-relaxed">
          {ZH_TW.prefabModal.desc}（目前選取 {selectedCount} 個元件）
        </p>

        <div>
          <label
            htmlFor="prefab-name-input"
            className="block text-xs font-bold text-slate-700 mb-1.5"
          >
            {ZH_TW.prefabModal.nameLabel}
          </label>
          <input
            id="prefab-name-input"
            type="text"
            autoFocus
            required
            value={name}
            onChange={(e) => setName(e.target.value)}
            placeholder={ZH_TW.prefabModal.namePlaceholder}
            className="w-full h-9 px-3 text-xs font-semibold border border-slate-300 rounded-md focus:outline-none focus:ring-2 focus:ring-blue-600/30 focus:border-blue-600"
          />
        </div>

        <div className="flex items-center justify-end gap-2 pt-2">
          <button
            type="button"
            onClick={onClose}
            className="h-8 px-3 text-xs font-bold rounded-md border border-slate-300 text-slate-700 hover:bg-slate-50"
          >
            {ZH_TW.prefabModal.cancel}
          </button>
          <button
            type="submit"
            className="h-8 px-4 text-xs font-bold rounded-md bg-blue-700 hover:bg-blue-800 text-white"
          >
            {ZH_TW.prefabModal.confirm}
          </button>
        </div>
      </form>
    </div>
  );
};
