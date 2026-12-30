"""Desktop entry point for the independent ANT configuration editor."""

import ctypes
import os
import tkinter as tk
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path
from tkinter import filedialog, messagebox, ttk

from connection import Endpoint, Readiness, SshAccess, UnknownHostKey, readiness, require_ready
from dialogs import RemoteBrowser, SshDialog, ValueDialog
from document import Document, SECTION_NAMES, children, is_container, path_label, summary, value_type
from storage import LocalTarget, RemoteTarget, list_sftp


BUS = 'bus.yaml'
ANT = 'ant_ui.json'


@dataclass
class LoadedFile:
    target: LocalTarget | RemoteTarget
    doc: Document


def style_window(root):
    root.configure(background='#f1f5f9')
    root.option_add('*Font', ('Inter', 10))
    style = ttk.Style(root)
    style.theme_use('clam')
    style.configure('.', font=('Inter', 10), foreground='#14213a', background='#ffffff')
    style.configure('Muted.TLabel', foreground='#52647a')
    style.configure('Section.TLabel', font=('Inter', 12, 'bold'))
    style.configure('Title.TLabel', font=('Inter', 16, 'bold'), foreground='#f8fafc', background='#14213a')
    style.configure('Header.TFrame', background='#14213a')
    style.configure('Header.TLabel', foreground='#dbeafe', background='#14213a')
    style.configure('TButton', padding=(11, 6), relief='flat', background='#edf2f8', borderwidth=1)
    style.map('TButton', background=[('active', '#e0eafe'), ('disabled', '#f2f5f9')])
    style.configure('Primary.TButton', background='#1d4ed8', foreground='#ffffff')
    style.map('Primary.TButton', background=[('active', '#1e40af'), ('disabled', '#e8eef7')],
              foreground=[('disabled', '#667991')])
    style.configure('TMenubutton', padding=(8, 5), relief='flat', background='#edf2f8')
    style.configure('Treeview', rowheight=28, fieldbackground='#ffffff', borderwidth=0)
    style.configure('Treeview.Heading', background='#edf2f8', font=('Inter', 10, 'bold'), padding=(6, 6))
    style.map('Treeview', background=[('selected', '#dbeafe')], foreground=[('selected', '#14213a')])
    style.configure('TEntry', padding=(7, 5))


class Editor:
    def __init__(self, root):
        self.root = root
        root.title('ANT 配置编辑器')
        root.geometry('1240x760')
        root.minsize(940, 630)
        style_window(root)
        self.executor = ThreadPoolExecutor(max_workers=1, thread_name_prefix='ant-config-io')
        self.busy = False
        self.checking = False
        self.endpoint = None
        self.state = Readiness(False, False, '等待连接')
        self.files = {}
        self.ssh = None
        self.host_keys = {}
        self.kind = BUS
        self.group = ()
        self.rows = {}
        self.categories = {}
        self.ip = tk.StringVar(value='192.168.1.100')
        self.port = tk.StringVar(value='9100')
        self.query = tk.StringVar()
        self.file_status = tk.StringVar()
        self.foot = tk.StringVar(value='启动两个程序后，连接车体网关。')
        self.build()
        self.query.trace_add('write', lambda *_: self.draw_tree())
        self.root.bind('<Control-s>', lambda event: self.save())
        self.root.bind('<Control-o>', lambda event: self.open_file())
        self.root.bind('<Control-f>', lambda event: self.search.focus_set() if self.usable() else None)
        self.root.protocol('WM_DELETE_WINDOW', self.close)
        self.update_controls()
        self.root.after(150, self.tick)

    def build(self):
        header = ttk.Frame(self.root, style='Header.TFrame', padding=(20, 15))
        header.pack(fill='x')
        ttk.Label(header, text='ANT 配置编辑器', style='Title.TLabel').pack(side='left', padx=(0, 23))
        self.ant_state = ttk.Label(header, style='Header.TLabel')
        self.ant_state.pack(side='left', padx=(0, 16))
        self.gateway_state = ttk.Label(header, style='Header.TLabel')
        self.gateway_state.pack(side='left')

        connection_bar = ttk.Frame(self.root, padding=(20, 10))
        connection_bar.pack(fill='x', pady=(0, 1))
        ttk.Label(connection_bar, text='车体 IP').pack(side='left')
        self.ip_entry = ttk.Entry(connection_bar, textvariable=self.ip, width=21)
        self.ip_entry.pack(side='left', padx=(8, 17))
        ttk.Label(connection_bar, text='网关端口').pack(side='left')
        self.port_entry = ttk.Entry(connection_bar, textvariable=self.port, width=7)
        self.port_entry.pack(side='left', padx=8)
        self.connect_button = ttk.Button(connection_bar, text='检查并连接', style='Primary.TButton', command=self.connect)
        self.connect_button.pack(side='left')
        self.active_label = ttk.Label(connection_bar, style='Muted.TLabel')
        self.active_label.pack(side='left', padx=15)
        for entry in (self.ip_entry, self.port_entry):
            entry.bind('<Return>', lambda event: self.connect())

        bottom = ttk.Frame(self.root, padding=(17, 8))
        bottom.pack(side='bottom', fill='x', pady=(1, 0))
        ttk.Label(bottom, textvariable=self.foot, style='Muted.TLabel').pack(side='left', fill='x')

        workspace = ttk.Frame(self.root)
        workspace.pack(fill='both', expand=True)
        sidebar = ttk.Frame(workspace, width=235, padding=(13, 13))
        sidebar.pack(side='left', fill='y', padx=(0, 1))
        sidebar.pack_propagate(False)
        ttk.Label(sidebar, text='配置文件', style='Section.TLabel').pack(anchor='w', pady=(0, 8))
        self.tabs = {}
        for kind, title in ((BUS, '车体  ·  bus.yaml'), (ANT, '上位机  ·  ant_ui.json')):
            tab = ttk.Button(sidebar, text=title, command=lambda kind=kind: self.switch(kind))
            tab.pack(fill='x', pady=(0, 5))
            self.tabs[kind] = (tab, title)
        ttk.Separator(sidebar).pack(fill='x', pady=10)
        ttk.Label(sidebar, text='配置分类', style='Section.TLabel').pack(anchor='w', pady=(0, 8))
        group_panel = ttk.Frame(sidebar)
        group_panel.pack(fill='both', expand=True)
        self.groups = ttk.Treeview(group_panel, show='tree', selectmode='browse')
        self.groups.column('#0', width=184, minwidth=150)
        self.groups.pack(side='left', fill='both', expand=True)
        group_scroll = ttk.Scrollbar(group_panel, orient='vertical', command=self.groups.yview)
        group_scroll.pack(side='right', fill='y')
        self.groups.configure(yscrollcommand=group_scroll.set)
        self.groups.bind('<<TreeviewSelect>>', self.select_group)

        main = ttk.Frame(workspace, padding=(17, 13))
        main.pack(side='left', fill='both', expand=True)
        filebar = ttk.Frame(main)
        filebar.pack(fill='x')
        self.heading = ttk.Label(filebar, style='Section.TLabel')
        self.heading.pack(side='left')
        self.save_button = ttk.Button(filebar, text='保存到原文件', style='Primary.TButton', command=self.save)
        self.save_button.pack(side='right')
        self.reload_button = ttk.Button(filebar, text='重新读取', command=self.reload)
        self.reload_button.pack(side='right', padx=7)
        self.open_button = ttk.Menubutton(filebar, text='打开配置…')
        self.open_menu = tk.Menu(self.open_button, tearoff=False)
        self.open_button.configure(menu=self.open_menu)
        self.open_button.pack(side='right')
        self.path_status = ttk.Label(main, textvariable=self.file_status, style='Muted.TLabel', wraplength=680)
        self.path_status.pack(anchor='w', pady=(7, 14))
        main.bind('<Configure>', lambda event: self.path_status.configure(wraplength=max(240, event.width - 34)))

        tools = ttk.Frame(main)
        tools.pack(fill='x', pady=(0, 8))
        ttk.Label(tools, text='搜索').pack(side='left')
        self.search = ttk.Entry(tools, textvariable=self.query)
        self.search.pack(side='left', fill='x', expand=True, padx=8)
        self.add_button = ttk.Menubutton(tools, text='新增…')
        self.add_menu = tk.Menu(self.add_button, tearoff=False)
        self.add_menu.add_command(label='添加到配置根目录', command=lambda: self.mutate('root'))
        self.add_menu.add_command(label='添加到选中项同级', command=lambda: self.mutate('sibling'))
        self.add_menu.add_command(label='添加到选中对象或数组', command=lambda: self.mutate('child'))
        self.add_button.configure(menu=self.add_menu)
        self.add_button.pack(side='left')
        self.edit_button = ttk.Button(tools, text='编辑', command=lambda: self.mutate('edit'))
        self.edit_button.pack(side='left', padx=5)
        self.delete_button = ttk.Button(tools, text='删除', command=self.delete)
        self.delete_button.pack(side='left')

        self.table = ttk.Frame(main)
        self.table.pack(fill='both', expand=True)
        self.tree = ttk.Treeview(self.table, columns=('value', 'type', 'remark'), selectmode='browse')
        for col, label, width, minimum, stretch in (('#0', '字段', 242, 170, True),
                                                    ('value', '值', 207, 110, True),
                                                    ('type', '类型', 76, 65, False),
                                                    ('remark', '字段备注', 421, 210, True)):
            self.tree.heading(col, text=label, anchor='w')
            self.tree.column(col, width=width, minwidth=minimum, stretch=stretch)
        self.tree.grid(row=0, column=0, sticky='nsew')
        vertical = ttk.Scrollbar(self.table, orient='vertical', command=self.tree.yview)
        vertical.grid(row=0, column=1, sticky='ns')
        horizontal = ttk.Scrollbar(self.table, orient='horizontal', command=self.tree.xview)
        horizontal.grid(row=1, column=0, sticky='ew')
        self.tree.configure(yscrollcommand=vertical.set, xscrollcommand=horizontal.set)
        self.table.rowconfigure(0, weight=1)
        self.table.columnconfigure(0, weight=1)
        self.tree.bind('<<TreeviewSelect>>', self.selection_changed)
        self.tree.bind('<Double-1>', self.double_click)
        self.tree.bind('<Return>', lambda event: self.mutate('edit'))
        self.tree.bind('<Delete>', lambda event: self.delete())
        self.empty = ttk.Frame(self.table, padding=19)
        self.empty_title = ttk.Label(self.empty, style='Section.TLabel')
        self.empty_title.pack(pady=(0, 7))
        self.empty_detail = ttk.Label(self.empty, style='Muted.TLabel', justify='center', wraplength=500)
        self.empty_detail.pack()

        self.switch(BUS)

    def job(self, work, done, failed=None, prompt_parent=None):
        if self.busy:
            return
        self.busy = True
        self.update_controls()
        future = self.executor.submit(work)

        def poll():
            if not future.done():
                self.root.after(70, poll)
                return
            self.busy = False
            self.update_controls()
            parent = prompt_parent if prompt_parent is not None else self.root
            if not parent.winfo_exists():
                return
            try:
                result = future.result()
            except UnknownHostKey as exc:
                label = f'{exc.hostname}\n{exc.key.get_name()}  {exc.fingerprint}'
                if messagebox.askyesno('核对 SSH 主机密钥',
                                       f'{label}\n\n与车体可信记录核对后，允许本次运行连接？', parent=parent):
                    self.host_keys[exc.hostname] = exc.key
                    self.job(work, done, failed, prompt_parent)
                elif failed:
                    failed(ValueError('未确认车体主机密钥。'))
            except Exception as exc:
                if failed:
                    failed(exc)
                else:
                    messagebox.showerror('操作失败', str(exc), parent=parent)
            else:
                done(result)

        self.root.after(70, poll)

    def tick(self):
        if not self.busy and not self.checking:
            endpoint = self.endpoint
            self.checking = True
            check = self.executor.submit(readiness, endpoint)

            def poll():
                if not check.done():
                    self.root.after(70, poll)
                    return
                self.checking = False
                if endpoint != self.endpoint:
                    return
                try:
                    result = check.result()
                except Exception as exc:
                    result = Readiness(False, False, f'检查失败 · {exc}')
                self.set_readiness(result)

            self.root.after(70, poll)
        self.root.after(5500, self.tick)

    def connect(self):
        if self.busy:
            return
        try:
            endpoint = Endpoint.from_inputs(self.ip.get(), self.port.get())
        except ValueError as exc:
            messagebox.showerror('连接信息无效', str(exc), parent=self.root)
            return
        if self.endpoint != endpoint:
            if any(item.doc.dirty for item in self.files.values()):
                if not messagebox.askyesno('切换车体', '切换 IP 或端口会关闭已打开的配置。放弃未保存的修改？', parent=self.root):
                    return
            self.endpoint = endpoint
            self.files.clear()
            self.ssh = None
            self.state = Readiness(self.state.ant_running, False, '正在握手…')
            self.switch(self.kind)
        self.job(lambda: readiness(endpoint), self.set_readiness)

    def set_readiness(self, result):
        was_ready = self.state.ready
        self.state = result
        if result.ready and not was_ready:
            self.foot.set('两个程序已就绪，可以打开配置。')
        if was_ready and not result.ready:
            self.foot.set('连接中断，已锁定编辑和保存。')
        self.update_controls()

    def usable(self):
        return self.state.ready and not self.busy

    def loaded(self):
        return self.files.get(self.kind)

    def selected_path(self):
        selected = self.tree.selection()
        return self.rows.get(selected[0], ()) if selected else ()

    def selection_changed(self, event=None):
        item = self.loaded()
        path = self.selected_path()
        selected = bool(item and path and self.usable())
        self.edit_button.configure(state=tk.NORMAL if selected else tk.DISABLED)
        self.delete_button.configure(state=tk.NORMAL if selected else tk.DISABLED)
        self.add_menu.entryconfigure(1, state=tk.NORMAL if selected else tk.DISABLED)
        child = selected and is_container(item.doc.get(path))
        self.add_menu.entryconfigure(2, state=tk.NORMAL if child else tk.DISABLED)
        if selected and event is not None:
            self.foot.set(path_label(path))

    def update_controls(self):
        item = self.loaded()
        available = self.usable()
        self.ant_state.configure(text='●  ant_ui 已运行' if self.state.ant_running else '○  ant_ui 未运行')
        gateway = '●' if self.state.gateway_online else '○'
        detail = self.state.gateway_detail
        self.gateway_state.configure(text=f'{gateway}  车体网关 {detail[:72]}')
        self.connect_button.configure(state=tk.DISABLED if self.busy else tk.NORMAL)
        endpoint = self.endpoint
        self.active_label.configure(text=f'当前目标  {endpoint.ip}  ·  {endpoint.port}' if endpoint else '')
        self.open_button.configure(state=tk.NORMAL if available else tk.DISABLED)
        for button in (self.reload_button, self.add_button, self.search):
            button.configure(state=tk.NORMAL if available and item else tk.DISABLED)
        self.save_button.configure(state=tk.NORMAL if available and item and item.doc.dirty else tk.DISABLED)
        for kind, (button, title) in self.tabs.items():
            loaded = self.files.get(kind)
            suffix = '  *' if loaded and loaded.doc.dirty else ''
            button.configure(text=title + suffix, style='Primary.TButton' if self.kind == kind else 'TButton')
        if not self.state.ready:
            title = '等待两个程序就绪'
            details = '启动 Windows 上的 ant_ui.exe 和车体网关，在上方填写车体 IP 并连接。'
        elif item is None:
            title = f'选择 {self.kind}'
            details = '使用「打开配置」选择车体文件。' if self.kind == BUS else '使用「打开配置」选择上位机文件。'
        elif not self.tree.get_children():
            title = '没有匹配项' if self.query.get().strip() else '此配置分类为空'
            details = '修改搜索条件。' if self.query.get().strip() else '使用「新增」添加配置。'
        else:
            title = ''
        if title:
            self.empty_title.configure(text=title)
            self.empty_detail.configure(text=details)
            self.tree.grid_remove()
            self.empty.place(relx=0.5, rely=0.43, anchor='center')
        else:
            self.empty.place_forget()
            self.tree.grid()
        self.selection_changed()

    def switch(self, kind):
        self.kind = kind
        self.group = ()
        self.open_menu.delete(0, 'end')
        if kind == BUS:
            self.open_menu.add_command(label='打开车体 SFTP 文件…', command=self.open_remote)
            self.open_menu.add_command(label='打开本地或共享目录中的文件…', command=self.open_local)
        else:
            self.open_menu.add_command(label='选择上位机配置…', command=self.open_local)
        self.heading.configure(text='车体配置' if kind == BUS else '上位机配置')
        self.query.set('')
        self.draw_groups()
        self.draw_tree()

    def draw_groups(self):
        self.groups.delete(*self.groups.get_children())
        all_items = self.groups.insert('', 'end', text='全部配置')
        self.categories = {all_items: ()}
        item = self.loaded()
        if item:
            for key in item.doc.root:
                label = SECTION_NAMES.get(key, str(key))
                entry = self.groups.insert('', 'end', text=label)
                self.categories[entry] = (key,)
        for entry, path in self.categories.items():
            if path == self.group:
                self.groups.selection_set(entry)
                break
        else:
            self.group = ()
            self.groups.selection_set(all_items)

    def select_group(self, event=None):
        selection = self.groups.selection()
        if selection:
            path = self.categories.get(selection[0], ())
            if path != self.group:
                self.group = path
                self.draw_tree()

    def draw_tree(self, selection=None):
        item = self.loaded()
        prior_open = {path for row, path in self.rows.items() if self.tree.item(row, 'open')}
        selection = self.selected_path() if selection is None else selection
        self.tree.delete(*self.tree.get_children())
        self.rows.clear()
        self.file_status.set(item.target.label if item else '尚未打开文件')
        query = self.query.get().strip().casefold()
        remarks = item.doc.remarks() if item else {}

        def add_row(parent, path, value, inherited_match, ancestors):
            key = path[-1]
            label = str(key) if isinstance(key, str) else f'[{key}]'
            value_summary = summary(value)
            remark = remarks.get(path, '')
            if len(path) == 1 and key in SECTION_NAMES:
                label += '  ·  ' + SECTION_NAMES[key]
            remark_preview = '  '.join(remark.splitlines())
            searchable = f'{label} {value_summary} {path_label(path)} {remark_preview}'
            match = inherited_match or not query or query in searchable.casefold()
            item_id = self.tree.insert(parent, 'end', text=label,
                                       values=(value_summary[:500], value_type(value), remark_preview),
                                       open=bool(query) or path in prior_open or len(path) == 1)
            if id(value) not in ancestors:
                for child_key, child in children(value):
                    add_row(item_id, path + (child_key,), child, match, ancestors | {id(value)})
            if match or self.tree.get_children(item_id):
                self.rows[item_id] = path
            else:
                self.tree.delete(item_id)

        if item:
            if self.group:
                add_row('', self.group, item.doc.get(self.group), False, set())
            else:
                for key, value in children(item.doc.root):
                    add_row('', (key,), value, False, {id(item.doc.root)})
        for row, path in self.rows.items():
            if path == selection:
                self.tree.selection_set(row)
                self.tree.focus(row)
                self.tree.see(row)
                break
        self.update_controls()

    def double_click(self, event):
        row = self.tree.identify_row(event.y)
        if row and self.tree.identify_element(event.x, event.y) != 'Treeitem.indicator':
            self.tree.selection_set(row)
            if self.tree.identify_column(event.x) == '#3':
                item = self.loaded()
                path = self.rows[row]
                note = item.doc.remarks().get(path) if item else None
                if note:
                    messagebox.showinfo(path_label(path), note, parent=self.root)
            else:
                self.mutate('edit')
            return 'break'

    def mutate(self, action):
        item = self.loaded()
        if not item or not self.usable():
            return
        doc = item.doc
        path = self.selected_path()
        if action != 'root' and not path:
            return
        parent_path = path if action == 'child' else () if action == 'root' else path[:-1]
        parent = doc.get(parent_path)
        if not is_container(parent):
            return
        is_new = action != 'edit'
        old_key = Document.NEW_KEY if is_new else path[-1]
        named = value_type(parent) == '对象'
        initial = ('', '字符串', '') if is_new else (str(path[-1]), value_type(doc.get(path)), doc.editor_text(path))

        def apply(key, kind, value):
            if not self.usable():
                raise ConnectionError('两个程序就绪后才能应用修改。')
            if not is_new and key == initial[0]:
                key = old_key
            return doc.apply(parent_path, old_key, key, kind, value)

        dialog = ValueDialog(self.root, parent_path, named, initial, is_new, 'YAML' if self.kind == BUS else 'JSON', apply)
        result = dialog.show(dialog.first_focus)
        if result is not None:
            if self.group and self.group[0] not in doc.root:
                self.group = result[:1]
            if self.group and result[:1] != self.group:
                self.group = ()
            self.draw_groups()
            self.draw_tree(result)

    def delete(self):
        item = self.loaded()
        path = self.selected_path()
        if not self.usable() or not item or not path:
            return
        if not messagebox.askyesno('删除配置项', f'删除 {path_label(path)}？', parent=self.root):
            return
        if self.usable():
            item.doc.delete(path)
            if self.group == path:
                self.group = ()
            self.draw_groups()
            self.draw_tree(path[:-1])

    def confirm_replace(self):
        item = self.loaded()
        return not item or not item.doc.dirty or messagebox.askyesno(
            '当前文件有未保存的修改', '放弃当前修改并重新打开配置？', parent=self.root)

    def open_file(self):
        if self.kind == BUS:
            self.open_remote()
        else:
            self.open_local()

    def open_local(self):
        if not self.usable() or not self.confirm_replace():
            return
        kind = self.kind
        candidates = self.state.config_candidates if kind == ANT else ()
        current = self.loaded()
        options = {}
        if current and isinstance(current.target, LocalTarget):
            path = current.target.path
        else:
            path = Path(candidates[0]) if candidates else None
        if path:
            options.update(initialdir=str(path.parent), initialfile=path.name)
        extensions = [('YAML', '*.yaml *.yml')] if kind == BUS else [('JSON', '*.json')]
        path = filedialog.askopenfilename(parent=self.root, title=f'选择 {kind}', filetypes=extensions, **options)
        if path:
            endpoint = self.endpoint

            def work():
                require_ready(endpoint)
                target = LocalTarget.select(path)
                return LoadedFile(target, Document(kind, target.read()))

            self.job(work, lambda result: self.opened(kind, result))

    def open_remote(self):
        if not self.usable() or not self.confirm_replace():
            return
        endpoint = self.endpoint
        dialog = SshDialog(self.root, endpoint.ip, self.ssh)
        options = dialog.show(dialog.first_focus)
        if not options or self.endpoint != endpoint:
            return
        self.ssh = options
        access = SshAccess(options, self.host_keys)
        current = self.loaded()
        path = current.target.path if current and isinstance(current.target, RemoteTarget) else ''

        def list_directory(directory, done, failed):
            def work():
                require_ready(endpoint)
                return list_sftp(access, directory)

            self.job(work, done, failed, browser)

        def open_remote_file(path, failed):
            def work():
                require_ready(endpoint)
                target, payload = RemoteTarget.select(access, path)
                return LoadedFile(target, Document(BUS, payload))

            def done(result):
                browser.destroy()
                self.opened(BUS, result)

            self.job(work, done, failed, browser)

        browser = RemoteBrowser(self.root, path, list_directory, open_remote_file)
        browser.show(browser.path_entry)

    def opened(self, kind, item):
        self.files[kind] = item
        self.switch(kind)
        self.foot.set('配置已读取。')

    def reload(self):
        loaded = self.loaded()
        if not self.usable() or not loaded or not self.confirm_replace():
            return
        target, kind, endpoint = loaded.target, self.kind, self.endpoint

        def work():
            require_ready(endpoint)
            return LoadedFile(target, Document(kind, target.read()))

        self.job(work, lambda result: self.opened(kind, result))

    def save(self):
        loaded = self.loaded()
        if not self.usable() or not loaded or not loaded.doc.dirty:
            return
        endpoint = self.endpoint
        self.foot.set('正在校验并保存到原文件…')

        def work():
            require_ready(endpoint)
            payload = loaded.doc.bytes_to_save()
            backup = loaded.target.write(payload, loaded.doc.original, lambda: require_ready(endpoint))
            return backup, payload

        def done(result):
            backup, payload = result
            loaded.doc.mark_saved(payload)
            self.update_controls()
            self.foot.set(f'已保存，备份：{backup}')

        def failed(exc):
            self.foot.set('未确认保存成功，编辑内容已保留。')
            messagebox.showerror('保存失败', str(exc), parent=self.root)

        self.job(work, done, failed)

    def close(self):
        if self.busy:
            return
        if any(item.doc.dirty for item in self.files.values()):
            if not messagebox.askyesno('退出编辑器', '有未保存的修改。放弃修改并退出？', parent=self.root):
                return
        self.executor.shutdown(wait=False, cancel_futures=True)
        self.root.destroy()


def main():
    if os.name == 'nt':
        try:
            ctypes.windll.shcore.SetProcessDpiAwareness(1)
        except OSError:
            pass
    root = tk.Tk()
    Editor(root)
    root.mainloop()


if __name__ == '__main__':
    main()
