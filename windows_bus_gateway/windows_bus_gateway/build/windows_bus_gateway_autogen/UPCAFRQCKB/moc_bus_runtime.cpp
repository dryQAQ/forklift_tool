/****************************************************************************
** Meta object code from reading C++ file 'bus_runtime.h'
**
** Created by: The Qt Meta Object Compiler version 67 (Qt 5.12.8)
**
** WARNING! All changes made in this file will be lost!
*****************************************************************************/

#include "windows_bus_gateway/bus_runtime.h"
#include <QtCore/qbytearray.h>
#include <QtCore/qmetatype.h>
#if !defined(Q_MOC_OUTPUT_REVISION)
#error "The header file 'bus_runtime.h' doesn't include <QObject>."
#elif Q_MOC_OUTPUT_REVISION != 67
#error "This file was generated using the moc from 5.12.8. It"
#error "cannot be used with the include files from this version of Qt."
#error "(The moc has changed too much.)"
#endif

QT_BEGIN_MOC_NAMESPACE
QT_WARNING_PUSH
QT_WARNING_DISABLE_DEPRECATED
struct qt_meta_stringdata_busgw__BusRuntime_t {
    QByteArrayData data[9];
    char stringdata0[85];
};
#define QT_MOC_LITERAL(idx, ofs, len) \
    Q_STATIC_BYTE_ARRAY_DATA_HEADER_INITIALIZER_WITH_OFFSET(len, \
    qptrdiff(offsetof(qt_meta_stringdata_busgw__BusRuntime_t, stringdata0) + ofs \
        - idx * sizeof(QByteArrayData)) \
    )
static const qt_meta_stringdata_busgw__BusRuntime_t qt_meta_stringdata_busgw__BusRuntime = {
    {
QT_MOC_LITERAL(0, 0, 17), // "busgw::BusRuntime"
QT_MOC_LITERAL(1, 18, 13), // "statusChanged"
QT_MOC_LITERAL(2, 32, 0), // ""
QT_MOC_LITERAL(3, 33, 4), // "text"
QT_MOC_LITERAL(4, 38, 15), // "endpointChanged"
QT_MOC_LITERAL(5, 54, 4), // "host"
QT_MOC_LITERAL(6, 59, 13), // "std::uint16_t"
QT_MOC_LITERAL(7, 73, 4), // "port"
QT_MOC_LITERAL(8, 78, 6) // "onTick"

    },
    "busgw::BusRuntime\0statusChanged\0\0text\0"
    "endpointChanged\0host\0std::uint16_t\0"
    "port\0onTick"
};
#undef QT_MOC_LITERAL

static const uint qt_meta_data_busgw__BusRuntime[] = {

 // content:
       8,       // revision
       0,       // classname
       0,    0, // classinfo
       3,   14, // methods
       0,    0, // properties
       0,    0, // enums/sets
       0,    0, // constructors
       0,       // flags
       2,       // signalCount

 // signals: name, argc, parameters, tag, flags
       1,    1,   29,    2, 0x06 /* Public */,
       4,    2,   32,    2, 0x06 /* Public */,

 // slots: name, argc, parameters, tag, flags
       8,    0,   37,    2, 0x08 /* Private */,

 // signals: parameters
    QMetaType::Void, QMetaType::QString,    3,
    QMetaType::Void, QMetaType::QString, 0x80000000 | 6,    5,    7,

 // slots: parameters
    QMetaType::Void,

       0        // eod
};

void busgw::BusRuntime::qt_static_metacall(QObject *_o, QMetaObject::Call _c, int _id, void **_a)
{
    if (_c == QMetaObject::InvokeMetaMethod) {
        auto *_t = static_cast<BusRuntime *>(_o);
        Q_UNUSED(_t)
        switch (_id) {
        case 0: _t->statusChanged((*reinterpret_cast< const QString(*)>(_a[1]))); break;
        case 1: _t->endpointChanged((*reinterpret_cast< const QString(*)>(_a[1])),(*reinterpret_cast< std::uint16_t(*)>(_a[2]))); break;
        case 2: _t->onTick(); break;
        default: ;
        }
    } else if (_c == QMetaObject::IndexOfMethod) {
        int *result = reinterpret_cast<int *>(_a[0]);
        {
            using _t = void (BusRuntime::*)(const QString & );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&BusRuntime::statusChanged)) {
                *result = 0;
                return;
            }
        }
        {
            using _t = void (BusRuntime::*)(const QString & , std::uint16_t );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&BusRuntime::endpointChanged)) {
                *result = 1;
                return;
            }
        }
    }
}

QT_INIT_METAOBJECT const QMetaObject busgw::BusRuntime::staticMetaObject = { {
    &QObject::staticMetaObject,
    qt_meta_stringdata_busgw__BusRuntime.data,
    qt_meta_data_busgw__BusRuntime,
    qt_static_metacall,
    nullptr,
    nullptr
} };


const QMetaObject *busgw::BusRuntime::metaObject() const
{
    return QObject::d_ptr->metaObject ? QObject::d_ptr->dynamicMetaObject() : &staticMetaObject;
}

void *busgw::BusRuntime::qt_metacast(const char *_clname)
{
    if (!_clname) return nullptr;
    if (!strcmp(_clname, qt_meta_stringdata_busgw__BusRuntime.stringdata0))
        return static_cast<void*>(this);
    return QObject::qt_metacast(_clname);
}

int busgw::BusRuntime::qt_metacall(QMetaObject::Call _c, int _id, void **_a)
{
    _id = QObject::qt_metacall(_c, _id, _a);
    if (_id < 0)
        return _id;
    if (_c == QMetaObject::InvokeMetaMethod) {
        if (_id < 3)
            qt_static_metacall(this, _c, _id, _a);
        _id -= 3;
    } else if (_c == QMetaObject::RegisterMethodArgumentMetaType) {
        if (_id < 3)
            *reinterpret_cast<int*>(_a[0]) = -1;
        _id -= 3;
    }
    return _id;
}

// SIGNAL 0
void busgw::BusRuntime::statusChanged(const QString & _t1)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(&_t1)) };
    QMetaObject::activate(this, &staticMetaObject, 0, _a);
}

// SIGNAL 1
void busgw::BusRuntime::endpointChanged(const QString & _t1, std::uint16_t _t2)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(&_t1)), const_cast<void*>(reinterpret_cast<const void*>(&_t2)) };
    QMetaObject::activate(this, &staticMetaObject, 1, _a);
}
QT_WARNING_POP
QT_END_MOC_NAMESPACE
