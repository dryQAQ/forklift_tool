"""Dialogs for typed values and browsing the vehicle file system."""

import posixpath
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

from connection import SshOptions
from document import TYPES, path_label


class Dialog(tk.Toplevel):
    def __init__(self, parent, title, size):
        super().__init__(parent)
        self.title(title)
        self.transient(parent)
        self.minsize(*size)
        self.geometry(f'{size[0]}x{size[1]}+{parent.winfo_rootx() + 75}+{parent.winfo_rooty() + 65}')
        self.body = ttk.Frame(self, padding=18)
        self.body.pack(fill='both', expand=True)
        self.result = None
        self.bind('<Escape>', lambda event: self.destroy())

    def show(self, focus):
        self.wait_visibility()
        self.grab_set()
        focus.focus_set()
        self.wait_window()
        return self.result


class ValueDialog(Dialog):
    def __init__(self, parent, path, named, initial, is_new, format_name, apply):
        title = '新增配置项' if is_new else '编辑配置项'
        super().__init__(parent, title, (540, 390))
        self.apply = apply
        self.format_name = format_name
        self.key = tk.StringVar(value=initial[0])
        self.kind = tk.StringVar(value=initial[1])
        self.boolean = tk.StringVar(value='true')
        self.named = named
        ttk.Label(self.body, text=path_label(path), style='Section.TLabel', wraplength=495).pack(anchor='w')
        row = ttk.Frame(self.body)
        row.pack(fill='x', pady=(15, 12))
        if named:
            ttk.Label(row, text='字段名').pack(side='left')
            self.name_entry = ttk.Entry(row, textvariable=self.key)
            self.name_entry.pack(side='left', fill='x', expand=True, padx=(8, 15))
        ttk.Label(row, text='值类型').pack(side='left')
        options = TYPES + (('YAML 值',) if self.kind.get() == 'YAML 值' else ())
        type_picker = ttk.Combobox(row, textvariable=self.kind, values=options, state='readonly', width=11)
        type_picker.pack(side='left', padx=(8, 0))
        type_picker.bind('<<ComboboxSelected>>', self.type_changed)

        self.hint = ttk.Label(self.body, style='Muted.TLabel')
        self.hint.pack(anchor='w', pady=(0, 6))
        self.value_box = ttk.Frame(self.body)
        self.value_box.pack(fill='both', expand=True)
        self.text = tk.Text(self.value_box, wrap='word', undo=True, height=8, padx=10, pady=8,
                            relief='flat', highlightthickness=1, highlightbackground='#cbd5e1',
                            highlightcolor='#2563eb', font='TkFixedFont')
        self.text.insert('1.0', initial[2])
        self.boolean.set(initial[2] if initial[2] in ('true', 'false') else 'true')
        self.bool_picker = ttk.Combobox(self.value_box, textvariable=self.boolean,
                                       values=('true', 'false'), state='readonly', width=12)
        self.type_changed()
        controls = ttk.Frame(self.body)
        controls.pack(fill='x', side='bottom', pady=(16, 0))
        ttk.Button(controls, text='应用', style='Primary.TButton', command=self.submit).pack(side='right')
        ttk.Button(controls, text='取消', command=self.destroy).pack(side='right', padx=8)
        self.bind('<Control-Return>', lambda event: self.submit())
        self.first_focus = self.name_entry if is_new and named else self.value_widget()

    def value_widget(self):
        return self.bool_picker if self.kind.get() == '布尔值' else self.text

    def type_changed(self, event=None):
        kind = self.kind.get()
        self.text.pack_forget()
        self.bool_picker.pack_forget()
        if kind == '空值':
            self.hint.configure(text='值为 null')
        elif kind == '布尔值':
            self.hint.configure(text='选择布尔值')
            self.bool_picker.pack(anchor='w')
        else:
            structured = kind in ('对象', '数组', 'YAML 值')
            self.hint.configure(text=f'输入 {self.format_name} 内容' if structured else '值')
            if not self.text.get('1.0', 'end-1c').strip():
                if kind == '对象':
                    self.text.replace('1.0', 'end-1c', '{}')
                elif kind == '数组':
                    self.text.replace('1.0', 'end-1c', '[]')
            self.text.pack(fill='both', expand=True)

    def submit(self):
        kind = self.kind.get()
        text = self.boolean.get() if kind == '布尔值' else self.text.get('1.0', 'end-1c')
        if kind == '空值':
            text = 'null'
        try:
            self.result = self.apply(self.key.get(), kind, text)
        except Exception as exc:
            messagebox.showerror('无法应用配置项', str(exc), parent=self)
            return
        self.destroy()


class SshDialog(Dialog):
    def __init__(self, parent, host, current):
        super().__init__(parent, '连接车体文件系统', (505, 320))
        self.host = host
        self.user = tk.StringVar(value=current.user if current else '')
        self.port = tk.StringVar(value=str(current.port) if current else '22')
        self.password = tk.StringVar(value=current.password if current else '')
        self.identity = tk.StringVar(value=current.identity if current else '')
        ttk.Label(self.body, text=f'SFTP  ·  {host}', style='Section.TLabel').grid(row=0, columnspan=3, sticky='w', pady=(0, 14))
        self.body.columnconfigure(1, weight=1)
        self.first_focus = None
        for row, label, variable in ((1, '用户名', self.user), (2, 'SSH 端口', self.port),
                                     (3, '密码', self.password), (4, '私钥文件', self.identity)):
            ttk.Label(self.body, text=label).grid(row=row, column=0, padx=(0, 12), pady=5, sticky='w')
            options = {'show': '●'} if variable is self.password else {}
            entry = ttk.Entry(self.body, textvariable=variable, **options)
            entry.grid(row=row, column=1, sticky='ew', pady=5)
            if self.first_focus is None:
                self.first_focus = entry
        ttk.Button(self.body, text='浏览…', command=self.select_identity).grid(row=4, column=2, padx=(8, 0))
        ttk.Label(self.body, text='密码可留空以使用 SSH 代理或密钥。', style='Muted.TLabel').grid(row=5, columnspan=3, sticky='w', pady=(7, 14))
        ttk.Button(self.body, text='打开远程目录', style='Primary.TButton', command=self.submit).grid(row=6, columnspan=3, sticky='e')
        self.bind('<Return>', lambda event: self.submit())

    def select_identity(self):
        name = filedialog.askopenfilename(parent=self, title='选择 SSH 私钥')
        if name:
            self.identity.set(name)

    def submit(self):
        try:
            port = int(self.port.get())
            if not 1 <= port <= 65535 or not self.user.get().strip():
                raise ValueError()
        except ValueError:
            messagebox.showerror('检查连接信息', '请输入用户名和有效的 SSH 端口。', parent=self)
            return
        self.result = SshOptions(self.host, port, self.user.get().strip(), self.password.get(), self.identity.get())
        self.destroy()


class RemoteBrowser(Dialog):
    def __init__(self, parent, path, list_directory, open_file):
        super().__init__(parent, '选择车体 bus.yaml', (650, 460))
        self.list_directory = list_directory
        self.open_file = open_file
        self.path = tk.StringVar(value=path)
        self.directory = ''
        self.rows = {}
        ttk.Label(self.body, text='车体路径', style='Section.TLabel').pack(anchor='w', pady=(0, 8))
        row = ttk.Frame(self.body)
        row.pack(fill='x', pady=(0, 8))
        self.path_entry = ttk.Entry(row, textvariable=self.path)
        self.path_entry.pack(side='left', fill='x', expand=True)
        ttk.Button(row, text='浏览目录', command=lambda: self.load(self.path.get().strip())).pack(side='left', padx=(8, 0))
        ttk.Button(row, text='上一级', command=self.up).pack(side='left', padx=(6, 0))
        self.status = ttk.Label(self.body, style='Muted.TLabel', wraplength=585)
        self.status.pack(anchor='w', side='bottom', pady=(5, 0))
        controls = ttk.Frame(self.body)
        controls.pack(fill='x', side='bottom', pady=(10, 0))
        ttk.Button(controls, text='打开配置', style='Primary.TButton', command=self.select).pack(side='right')
        ttk.Button(controls, text='取消', command=self.destroy).pack(side='right', padx=8)
        listing = ttk.Frame(self.body)
        listing.pack(fill='both', expand=True)
        self.tree = ttk.Treeview(listing, columns=('type',), show='tree headings', selectmode='browse')
        self.tree.heading('#0', text='名称', anchor='w')
        self.tree.heading('type', text='类型', anchor='w')
        self.tree.column('type', width=95, stretch=False)
        self.tree.pack(side='left', fill='both', expand=True)
        scroll = ttk.Scrollbar(listing, orient='vertical', command=self.tree.yview)
        scroll.pack(side='right', fill='y')
        self.tree.configure(yscrollcommand=scroll.set)
        self.tree.bind('<<TreeviewSelect>>', self.row_selected)
        self.tree.bind('<Double-1>', self.select)
        self.path_entry.bind('<Return>', self.select)
        self.after_idle(lambda: self.load(posixpath.dirname(path) if path else ''))

    def load(self, path):
        self.status.configure(text='正在读取车体目录…')
        self.list_directory(path, self.loaded, self.failed)

    def loaded(self, listing):
        if not self.winfo_exists():
            return
        self.directory, entries = listing
        self.path.set(self.directory)
        self.rows.clear()
        self.tree.delete(*self.tree.get_children())
        for name, directory, link in entries:
            if not (directory or link or name.lower().endswith(('.yaml', '.yml'))):
                continue
            kind = '目录' if directory else '符号链接' if link else 'YAML'
            item = self.tree.insert('', 'end', text=name, values=(kind,))
            self.rows[item] = (name, directory, link)
        self.status.configure(text='可直接输入车体上的配置文件绝对路径或 ~/ 路径。')

    def failed(self, exc):
        if self.winfo_exists():
            self.status.configure(text=str(exc))

    def up(self):
        if self.directory:
            self.load(posixpath.dirname(self.directory))

    def row_selected(self, event=None):
        selection = self.tree.selection()
        if selection:
            self.path.set(posixpath.join(self.directory, self.rows[selection[0]][0]))

    def select(self, event=None):
        path = self.path.get().strip()
        if not path:
            return
        selection = self.tree.selection()
        if selection:
            name, directory, link = self.rows[selection[0]]
            if path == posixpath.join(self.directory, name) and (directory or (link and not name.endswith(('.yaml', '.yml')))):
                self.load(path)
                return
        if path.lower().endswith(('.yaml', '.yml')):
            self.status.configure(text='正在读取配置…')
            self.open_file(path, self.failed)
        else:
            self.load(path)
