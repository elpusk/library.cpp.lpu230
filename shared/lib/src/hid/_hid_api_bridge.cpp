#include <iostream>
#include <sstream>
#include <filesystem>

#include <mp_cstring.h>
#include <mp_elpusk.h>
#include <hid/_hid_api_bridge.h>
#include <hid/_vhid_info.h>

#if !defined(_WIN32) && defined(_SET_THREAD_NAME_)
#include <pthread.h>
#endif

#ifdef _WIN32

extern "C"
{
#include <hidsdi.h>
}

#include <cfgmgr32.h>
#include <setupapi.h>

#ifdef _DEBUG
//#undef __THIS_FILE_ONLY__
#define __THIS_FILE_ONLY__
#undef __VIRTUAL_IBUTTON_DATA__

#include <atltrace.h>
#endif

#pragma comment(lib, "hid.lib")
#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "Cfgmgr32.lib")
#endif //_WIN32

/**
* local function prototype
*/
#ifdef _WIN32
//////////////////////////////////////////////////////////
// for windows

static struct hid_device_info* _hid_internal_get_device_info(const wchar_t* path);

static struct hid_device_info* _hid_enumerate(_mp::clog* p_clog,libusb_context* usb_context, unsigned short vendor_id, unsigned short product_id);
#else
//////////////////////////////////////////////////////////
// for linux
/**
  Max length of the result: "000-000.000.000.000.000.000.000:000.000" (39 chars).
  64 is used for simplicity/alignment.
*/
static  void _hidapi_get_path(char (*result)[64], libusb_device* dev, int config_number, int interface_number);

//modified make_path of hidapi
static char* _hidapi_make_path(libusb_device* dev, int config_number, int interface_number);

//modified create_device_info_for_device of hidapi
static struct hid_device_info* _hidapi_create_device_info_for_device(libusb_device* device, struct libusb_device_descriptor* desc, int config_number, int interface_num);

static struct hid_device_info* _hid_enumerate(_mp::clog* p_clog,libusb_context* usb_context, unsigned short w_vid, unsigned short w_pid);
#endif //_WIN32
static void  _hid_free_enumeration(struct hid_device_info* devs);

/**
* local function body
*/
#ifdef _WIN32
//////////////////////////////////////////////////////////
// for windows

struct hid_device_info* _hid_internal_get_device_info(const wchar_t* path)
{
    struct hid_device_info* dev = NULL; /* return object */

    unsigned short w_v(0), w_p(0);
    int n_v(0), n_p(0), n_inf(0);

    std::wstring s_low_path(path);
    _mp::cstring::to_lower(s_low_path);

    n_v = _mp::coperation::get_usb_vid_from_path(s_low_path);
    if (n_v < 0) {
        return NULL;
    }
    n_p = _mp::coperation::get_usb_pid_from_path(s_low_path);
    if (n_p < 0) {
        return NULL;
    }
    w_v = (unsigned short)n_v;
    w_p = (unsigned short)n_p;

    n_inf = _mp::coperation::get_usb_inf_from_path(s_low_path);

    /* Create the record. */
    dev = (struct hid_device_info*)calloc(1, sizeof(struct hid_device_info));

    if (dev == NULL) {
        return NULL;
    }

    /* Fill out the record */
    dev->next = NULL;

    std::string spath = _mp::cstring::get_mcsc_from_unicode(std::wstring(path));
    dev->path = (char*)calloc(spath.size() + 1, sizeof(char));
    memset(dev->path, 0, spath.size() + 1);
    memcpy(dev->path, spath.c_str(), spath.size());
    dev->interface_number = n_inf;

    /* VID/PID */
    dev->vendor_id = w_v;
    dev->product_id = w_p;

    /* detect bus type before reading string descriptors */
    dev->bus_type = HID_API_BUS_USB;

    return dev;
}

struct hid_device_info* _hid_enumerate(_mp::clog* p_clog,libusb_context* usb_context, unsigned short vendor_id, unsigned short product_id)
{
    struct hid_device_info* root = NULL; /* return object */
    struct hid_device_info* cur_dev = NULL;
    GUID interface_class_guid;
    CONFIGRET cr = CR_SUCCESS;
    std::vector<wchar_t> v_device_interface_list;
    DWORD len;

    if (hid_init() < 0) {
        /* register_global_error: global error is reset by hid_init */
        return NULL;
    }

    /* Retrieve HID Interface Class GUID */
    HidD_GetHidGuid(&interface_class_guid);

    /* Get the list of all device interfaces belonging to the HID class. */
    /* Retry in case of list was changed between calls to
      CM_Get_Device_Interface_List_SizeW and CM_Get_Device_Interface_ListW */
    do {
        cr = CM_Get_Device_Interface_List_SizeW(&len, &interface_class_guid, NULL, CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
        if (cr != CR_SUCCESS) {
            if (p_clog) {
                p_clog->log_fmt(L"[E] %ls : Failed to get size of HID device interface list.\n", __WFUNCTION__);
            }
            break;
        }

        v_device_interface_list.resize(len, 0);
        std::fill(v_device_interface_list.begin(), v_device_interface_list.end(), 0);

        cr = CM_Get_Device_Interface_ListW(&interface_class_guid, NULL, &v_device_interface_list[0], v_device_interface_list.size(), CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
        if (cr != CR_SUCCESS && cr != CR_BUFFER_SMALL) {
            if (p_clog)
                p_clog->log_fmt(L"[E] %ls : Failed to get HID device interface list.\n", __WFUNCTION__);
        }
    } while (cr == CR_BUFFER_SMALL);

    if (cr != CR_SUCCESS) {
        return root;
    }

    std::set<std::wstring> set_before_filter, set_after_filter;
    /* Iterate over each device interface in the HID class, looking for the right one. */
    for (wchar_t* device_interface = &v_device_interface_list[0]; *device_interface; device_interface += wcslen(device_interface) + 1) {
        unsigned short w_v(0), w_p(0);
        int n_v(0), n_p(0);

        std::wstring s_low_path(device_interface);
        _mp::cstring::to_lower(s_low_path);

        n_v = _mp::coperation::get_usb_vid_from_path(s_low_path);
        if (n_v < 0) {
            continue;
        }
        n_p = _mp::coperation::get_usb_pid_from_path(s_low_path);
        if (n_p < 0) {
            continue;
        }

        set_before_filter.insert(s_low_path);
        if (s_low_path.size() >= 3) {
            if (s_low_path.compare(s_low_path.size() - 3, 3, L"kbd") == 0) {
                // the last string of s_low_path is "kbd".
                continue;//ignore keyboard device
            }
            if (s_low_path.compare(s_low_path.size() - 3, 3, L"mou") == 0) {
                // the last string of s_low_path is "mou".
                continue;//ignore mouse device
            }
        }
        set_after_filter.insert(s_low_path);

        w_v = (unsigned short)n_v;
        w_p = (unsigned short)n_p;


        /* Check the VID/PID to see if we should add this
           device to the enumeration list. */
        if ((vendor_id == 0x0 || w_v == vendor_id) &&
            (product_id == 0x0 || w_p == product_id)) {

            /* VID/PID match. Create the record. */
            struct hid_device_info* tmp = _hid_internal_get_device_info(device_interface);

            if (tmp == NULL) {
                continue;
            }

            if (cur_dev) {
                cur_dev->next = tmp;
            }
            else {
                root = tmp;
            }
            cur_dev = tmp;
        }
    }//end for

    if (root == NULL) {
        if (vendor_id == 0 && product_id == 0) {
            //if(p_clog)
            //  p_clog->log_fmt(L"[W] %ls : No HID devices found in the system.\n", __WFUNCTION__);
        }
        else {
            //if(m_p_clog)
            //  m_p_clog->log_fmt(L"[W] %ls : No HID devices with requested VID/PID found in the system.\n", __WFUNCTION__);
        }
    }

    return root;
}
#else
//////////////////////////////////////////////////////////
// for linux
/**
  Max length of the result: "000-000.000.000.000.000.000.000:000.000" (39 chars).
  64 is used for simplicity/alignment.
*/
void _hidapi_get_path(char (*result)[64], libusb_device* dev, int config_number, int interface_number)
{
    char* str = *result;

    /* Note that USB3 port count limit is 7; use 8 here for alignment */
    uint8_t port_numbers[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    int num_ports = libusb_get_port_numbers(dev, port_numbers, 8);

    if (num_ports > 0) {
        int n = snprintf(str, sizeof("000-000"), "%u-%u", libusb_get_bus_number(dev), port_numbers[0]);
        for (uint8_t i = 1; i < num_ports; i++) {
            n += snprintf(&str[n], sizeof(".000"), ".%u", port_numbers[i]);
        }
        n += snprintf(&str[n], sizeof(":000.000"), ":%u.%u", (uint8_t)config_number, (uint8_t)interface_number);
        str[n] = '\0';
    }
    else {
        /* Likely impossible, but check: USB3.0 specs limit number of ports to 7 and buffer size here is 8 */
        if (num_ports == LIBUSB_ERROR_OVERFLOW) {
            //LOG("make_path() failed. buffer overflow error\n");
        }
        else {
            //LOG("make_path() failed. unknown error\n");
        }
        str[0] = '\0';
    }
}

//modified make_path of hidapi
char* _hidapi_make_path(libusb_device* dev, int config_number, int interface_number)
{
    char str[64];
    _hidapi_get_path(&str, dev, config_number, interface_number);
    return strdup(str);

}

//modified create_device_info_for_device of hidapi
struct hid_device_info* _hidapi_create_device_info_for_device(libusb_device* device, struct libusb_device_descriptor* desc, int config_number, int interface_num)
{
    struct hid_device_info* cur_dev = (struct hid_device_info*)calloc(1, sizeof(struct hid_device_info));
    if (cur_dev == NULL) {
        return NULL;
    }

    /* VID/PID */
    cur_dev->vendor_id = desc->idVendor;
    cur_dev->product_id = desc->idProduct;

    cur_dev->release_number = desc->bcdDevice;

    cur_dev->interface_number = interface_num;

    cur_dev->bus_type = HID_API_BUS_USB;

    cur_dev->path = _hidapi_make_path(device, config_number, interface_num);

    return cur_dev;
}

struct hid_device_info* _hid_enumerate(_mp::clog* p_clog,libusb_context* usb_context, unsigned short w_vid, unsigned short w_pid)
{
    libusb_device** devs;
    libusb_device* dev;
    libusb_device_handle* handle = NULL;
    ssize_t num_devs;
    int i = 0;

    struct hid_device_info* root = NULL; /* return object */
    struct hid_device_info* cur_dev = NULL;

    if (hid_init() < 0)
        return NULL;

    num_devs = libusb_get_device_list(usb_context, &devs);
    if (num_devs < 0)
        return NULL;
    while ((dev = devs[i++]) != NULL) {
        struct libusb_device_descriptor desc;
        struct libusb_config_descriptor* conf_desc = NULL;
        int j, k;

        int res = libusb_get_device_descriptor(dev, &desc);
        if (res < 0)
            continue;

        unsigned short dev_vid = desc.idVendor;
        unsigned short dev_pid = desc.idProduct;

        if ((w_vid != 0x0 && w_vid != dev_vid) ||
            (w_pid != 0x0 && w_pid != dev_pid)) {
            continue;
        }

        res = libusb_get_active_config_descriptor(dev, &conf_desc);
        if (res < 0)
            libusb_get_config_descriptor(dev, 0, &conf_desc);
        if (conf_desc) {
            for (j = 0; j < conf_desc->bNumInterfaces; j++) {
                const struct libusb_interface* intf = &conf_desc->interface[j];
                for (k = 0; k < intf->num_altsetting; k++) {
                    const struct libusb_interface_descriptor* intf_desc;
                    intf_desc = &intf->altsetting[k];

                    if (intf_desc->bInterfaceClass == LIBUSB_CLASS_HID) {
                        struct hid_device_info* tmp;
                        //
                        tmp = _hidapi_create_device_info_for_device(dev, &desc, conf_desc->bConfigurationValue, intf_desc->bInterfaceNumber);

                        if (tmp) {
                            if (cur_dev) {
                                cur_dev->next = tmp;
                            }
                            else {
                                root = tmp;
                            }
                            cur_dev = tmp;
                        }
                        break;
                    }
                } /* altsettings */
            } /* interfaces */
            libusb_free_config_descriptor(conf_desc);
        }
    }

    libusb_free_device_list(devs, 1);

    return root;
}
#endif //_WIN32
void  _hid_free_enumeration(struct hid_device_info* devs)
{
    struct hid_device_info* d = devs;
    while (d) {
        struct hid_device_info* next = d->next;
        free(d->path);
        free(d->serial_number);
        free(d->manufacturer_string);
        free(d->product_string);
        free(d);
        d = next;
    }
}


/**
* member function bodies
*/
_hid_api_bridge::_hid_api_bridge() :
    m_p_clog(nullptr)
    , m_atll_req_q_check_interval_mmsec(_hid_api_bridge::const_default_req_q_check_interval_mmsec_of_child)
    , m_atll_hid_write_interval_mmsec(_hid_api_bridge::const_default_hid_write_interval_mmsec)
    , m_atll_hid_read_interval_mmsec(_hid_api_bridge::const_default_hid_read_interval_mmsec)
    , m_s_class_name(L"_hid_api_bridge")
    , m_b_ini(false)
    , m_n_map_index(_vhid_info::const_map_index_invalid)
{
    m_ptr_usb_lib = std::make_shared<_mp::clibusb>();

    if (hid_init() == 0) {
        m_b_ini = true;

#if defined(__APPLE__) && HID_API_VERSION >= HID_API_MAKE_VERSION(0, 12, 0)
        // To work properly needs to be called before hid_open/hid_open_path after hid_init.
        // Best/recommended option - call it right after hid_init.
        hid_darwin_set_open_exclusive(0);
#endif

    }
}

_hid_api_bridge::_hid_api_bridge(_mp::clog* p_clog) :
    m_p_clog(p_clog)
    , m_atll_req_q_check_interval_mmsec(_hid_api_bridge::const_default_req_q_check_interval_mmsec_of_child)
    , m_atll_hid_write_interval_mmsec(_hid_api_bridge::const_default_hid_write_interval_mmsec)
    , m_atll_hid_read_interval_mmsec(_hid_api_bridge::const_default_hid_read_interval_mmsec)
    , m_s_class_name(L"_hid_api_bridge")
    , m_b_ini(false)
    , m_n_map_index(_vhid_info::const_map_index_invalid)
{
    m_ptr_usb_lib = std::make_shared<_mp::clibusb>();

    if (hid_init() == 0) {
        m_b_ini = true;

#if defined(__APPLE__) && HID_API_VERSION >= HID_API_MAKE_VERSION(0, 12, 0)
        // To work properly needs to be called before hid_open/hid_open_path after hid_init.
        // Best/recommended option - call it right after hid_init.
        hid_darwin_set_open_exclusive(0);
#endif

    }
}

_hid_api_bridge::~_hid_api_bridge()
{
    if (m_b_ini) {
        for( auto item : m_map_lpu237_disable_ibutton) {
            if (item.second) {
#if defined(_WIN32) && defined(_DEBUG) && defined(__THIS_FILE_ONLY__)
                struct hid_device_info* p_hid_dev_inf = hid_get_device_info(item.first);
                if (p_hid_dev_inf) {

                    ATLTRACE(" ^________^ device auto closed-%s, vendor_id:0x%x, product_id:0x%x, interface_number:%d.\n",
                        p_hid_dev_inf->path,
                        p_hid_dev_inf->vendor_id,
                        p_hid_dev_inf->product_id,
                        p_hid_dev_inf->interface_number
                    );
                }
#endif
                //_lpu237_ibutton_enable(item.first, true); // enable i-button listening.
            }
		}//end for

        for (auto item : m_map_hid_dev) {
            hid_device* p_dev = std::get<0>(item.second);
            bool b_exclusive = std::get<1>(item.second);
            std::string s_path = std::get<2>(item.second);
            _hid_api_bridge::_type_ptr_hid_report_size_map ptr_map = std::get<3>(item.second);
            std::shared_ptr<std::mutex> ptr_mutex = std::get<4>(item.second);
            _hid_api_bridge::_crx_worker::type_ptr ptr_worker = std::get<6>(item.second);

            ptr_worker.reset();

            if(p_dev){
                hid_close(p_dev);
            }
        }//end for

        hid_exit();
    }

    m_ptr_usb_lib.reset();
}

bool _hid_api_bridge::is_ini() const
{
    return m_b_ini;
}

std::set< std::tuple<std::string, unsigned short, unsigned short, int,std::string> > _hid_api_bridge::hid_enumerate()
{
    std::set< std::tuple<std::string, unsigned short, unsigned short, int, std::string> > st;

    struct hid_device_info *p_devs = NULL, *p_devs_org = NULL;

    do {
        std::lock_guard<std::mutex> lock(_hid_api_bridge::get_mutex_for_hidapi());//
        if (!m_b_ini) {
            continue;
        }
        /**
        * don't use the hid_enumerate() of hidapi. it will occur packet-losting.
        */
        p_devs_org = p_devs = _hid_enumerate(m_p_clog,m_ptr_usb_lib->get_context(), 0x0, 0x0);

        while (p_devs) {
            st.emplace(
                std::string(p_devs->path),
                p_devs->vendor_id,
                p_devs->product_id,
                p_devs->interface_number,
                std::string()
            );
            p_devs = p_devs->next;
        }
        _hid_free_enumeration(p_devs_org);
    } while (false);

	return st;
}

/**
* @brief check is open or not
* @param path - primitive path
* @return first true - open, false not open or error, second - the opened device of the index of map. third - true(exclusive open), false(shared open or not open )
*/
std::tuple<bool, int, bool> _hid_api_bridge::is_open(const char* path) const
{
    bool b_result(false);
    int n_index(-1);
    bool b_exclusive_open(false);

    do {
        if (path == nullptr) {
            continue;
        }

        std::lock_guard<std::mutex> lock(_hid_api_bridge::get_mutex_for_hidapi());//

        for (auto item : m_map_hid_dev) {
            hid_device* p_hid = std::get<0>(item.second);
            if (p_hid == nullptr) {
                continue;
            }
            //
            hid_device_info* p_info = hid_get_device_info(p_hid);
            if (p_info == NULL) {
                continue;
            }
            if (p_info->path == NULL) {
                continue;
            }
            //
            std::string s(p_info->path);
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });

			std::string spath(path);
            std::transform(spath.begin(), spath.end(), spath.begin(), [](unsigned char c) { return std::tolower(c); });

            if (s.compare(spath) == 0) {
                n_index = item.first;
                b_exclusive_open = std::get<1>(item.second);
                b_result = true;
                break; //opened device exit while
            }
        }//end for

    } while (false);
    return std::make_tuple(b_result,n_index,b_exclusive_open);
}


int _hid_api_bridge::api_open_path(const char* path)
{
    int n_index(-1);
    std::lock_guard<std::mutex> lock(_hid_api_bridge::get_mutex_for_hidapi());
    bool b_need_close(false);
    hid_device* p_dev(nullptr);

    do {
        if (!m_b_ini) {
            if (m_p_clog) {
                m_p_clog->log_fmt(L"[E] %ls : !m_b_ini.\n", __WFUNCTION__);
                m_p_clog->trace(L"[E] %ls : !m_b_ini.\n", __WFUNCTION__);
            }
            continue;
        }
        int n_map_index = m_n_map_index;
        p_dev = hid_open_path(path);
        if (p_dev==nullptr) {
            if (m_p_clog) {
                std::filesystem::path ps(path);
                m_p_clog->log_fmt(L"[E] %ls : hid_open_path() return null(%ls).\n", __WFUNCTION__, ps.wstring().c_str());
                m_p_clog->trace(L"[E] %ls : hid_open_path() return null(%ls).\n", __WFUNCTION__, ps.wstring().c_str());

                const wchar_t* ps_error = hid_error(NULL);
                if (ps_error) {
                    m_p_clog->log_fmt(L"[E] error reason : %ls\n", ps_error);
                    m_p_clog->trace(L"[E] error reason : %ls\n", ps_error);
                }
            }
            continue;
        }
        // create map index
        if (n_map_index == _vhid_info::const_map_index_invalid) {
            n_map_index = _vhid_info::const_map_index_min;
        }
        else if (n_map_index == _vhid_info::const_map_index_max) {
            n_map_index = _vhid_info::const_map_index_min;
        }
        else {
            n_map_index += _vhid_info::const_map_index_inc_unit;
        }

        if (m_map_hid_dev.find(n_map_index) != std::end(m_map_hid_dev)) {
            continue; // already open
            //hid_close(m_map_hid_dev[n_map_index].first);
            //m_map_hid_dev.erase(n_map_index);
        }

		b_need_close = true; // need to close if error occurs after this line.

        //primitive device always exclusive mode
        _mp::type_v_buffer v_buf(HID_API_MAX_REPORT_DESCRIPTOR_SIZE, 0);

        int n_d = hid_get_report_descriptor(p_dev, &v_buf[0], v_buf.size());
        if (n_d < 0) {
            continue; //error
        }
        if (n_d == 0) {
            continue; //error
        }
        v_buf.resize(n_d);
        std::optional<_hid_api_bridge::_type_hid_report_size_map> report_size_map = _parse_hid_report_size(&v_buf[0], v_buf.size());
        if(!report_size_map) {
            continue; //error
		}

        int n_setblock = hid_set_nonblocking(p_dev, 1); // 항상 nonblocking mode.
        if (n_setblock != 0) {
            continue; //error
        }
        /*
        for( auto item : report_size_map.value()) {
            uint8_t c_report_id = std::get<0>(item);
            int n_size_in_report = std::get<1>(item).in_bytes;
            int n_size_out_report = std::get<1>(item).out_bytes;

        }//end for
        */

        std::shared_ptr<_mp::type_next_io> ptr_next_io( new _mp::type_next_io(_mp::next_io_none));

        _hid_api_bridge::_type_tuple_hid_dev_lock_path para = std::make_tuple(
            p_dev
            , false
            , std::string(path)
            , std::make_shared<_hid_api_bridge::_type_hid_report_size_map>(*report_size_map)
            , std::make_shared<std::mutex>()
            , ptr_next_io
        );
        _hid_api_bridge::_crx_worker::type_ptr ptr_worker(new _hid_api_bridge::_crx_worker(para, n_map_index));
        m_map_hid_dev[n_map_index] = std::make_tuple(
            std::get<0>(para)
            , std::get<1>(para)
            , std::get<2>(para)
            , std::get<3>(para)
            , std::get<4>(para)
            , ptr_next_io
            , ptr_worker
        );
        n_index = m_n_map_index = n_map_index;
		b_need_close = false; // successfully open, no need to close.

        ptr_worker->start();

		// this is dregon.
        struct hid_device_info* p_hid_dev_inf = hid_get_device_info(p_dev);
        if (!p_hid_dev_inf) {
            continue;
        }
        do {
            if (p_hid_dev_inf->vendor_id != _mp::_elpusk::const_usb_vid) {
                continue;
            }
            if (p_hid_dev_inf->product_id != _mp::_elpusk::_lpu237::const_usb_pid && p_hid_dev_inf->product_id != _mp::_elpusk::_lpu238::const_usb_pid) {
                continue;
            }
            // here lpu237 & lpu238 device only
            /*
            if (_lpu237_ibutton_enable(p_dev, false)) {// disable i-button listening.
                m_map_lpu237_disable_ibutton[p_dev] = true; // remember disable i-button
            }
            */
        } while (false);
#if defined(_WIN32) && defined(_DEBUG) && defined(__THIS_FILE_ONLY__)
        ATLTRACE(" ^________^ device open-%s, vendor_id:0x%x, product_id:0x%x, interface_number:%d.\n",
            p_hid_dev_inf->path,
            p_hid_dev_inf->vendor_id,
            p_hid_dev_inf->product_id,
            p_hid_dev_inf->interface_number
        );
#endif

    } while (false);

    if(b_need_close && p_dev) {
        hid_close(p_dev);
	}

    return n_index;
}

void _hid_api_bridge::api_close(int n_primitive_map_index)
{
    bool b_found(false);
    _hid_api_bridge::_type_map_hid_dev::iterator it;
    
    hid_device* p_dev = nullptr;
    bool b_exclusive_open = true;
    std::string s_path;
    _hid_api_bridge::_type_ptr_hid_report_size_map ptr_hid_report_size_map;
    std::shared_ptr<std::mutex> ptr_mutex;
    _hid_api_bridge::_crx_worker::type_ptr ptr_worker;
    std::shared_ptr<_mp::type_next_io> ptr_next_io;

    do {
        std::lock_guard<std::mutex> lock(_hid_api_bridge::get_mutex_for_hidapi());
        it = std::end(m_map_hid_dev);
        if (!m_b_ini) {
            continue;
        }

        it = m_map_hid_dev.find(n_primitive_map_index);
        if (it == std::end(m_map_hid_dev)) {
            continue;
        }

        b_found = true;
        std::tie(p_dev, b_exclusive_open, s_path, ptr_hid_report_size_map, ptr_mutex, ptr_next_io,ptr_worker) = it->second;
        m_map_hid_dev.erase(it);

    } while (false);

    do {
        if (!b_found) {
            continue; // not openned device.
        }
        if (!ptr_mutex) {
            continue;
        }

        std::lock_guard<std::mutex> l(*ptr_mutex);
        if (!p_dev) {
            continue;
        }
        //
        struct hid_device_info* p_hid_dev_inf = hid_get_device_info(p_dev);
        if (p_hid_dev_inf) {
            do {
                if (p_hid_dev_inf->vendor_id != _mp::_elpusk::const_usb_vid) {
                    continue;
                }
                if (p_hid_dev_inf->product_id != _mp::_elpusk::_lpu237::const_usb_pid && p_hid_dev_inf->product_id != _mp::_elpusk::_lpu238::const_usb_pid) {
                    continue;
                }
                // here lpu237 & lpu238 device only
                auto it = m_map_lpu237_disable_ibutton.find(p_dev);
                if (it != std::end(m_map_lpu237_disable_ibutton)) {
                    if (it->second) {
                        // enable i-button listening.
                        //_lpu237_ibutton_enable(p_dev, true); // enable i-button listening.(recover default )
                    }
                    m_map_lpu237_disable_ibutton.erase(it);
                }
            } while (false);

#if defined(_WIN32) && defined(_DEBUG) && defined(__THIS_FILE_ONLY__)
            ATLTRACE(" ^________^ device closed-%s, vendor_id:0x%x, product_id:0x%x, interface_number:%d.\n",
                p_hid_dev_inf->path,
                p_hid_dev_inf->vendor_id,
                p_hid_dev_inf->product_id,
                p_hid_dev_inf->interface_number
            );
#endif
        }

    } while (false);

    if (b_found) {
        // std::lock_guard<std::mutex> l(*ptr_mutex); 가 걸린 상태에서 하면 rx worker 와 dead-lock 걸릴 수 있음.
        ptr_worker.reset();
        hid_close(p_dev);
    }
    
}

void _hid_api_bridge::_add_rx_q(int n_map_index)
{
    do {
        int n_primitive_map_index(-1);
        bool b_compositive_type(false);
        std::tie(n_primitive_map_index, b_compositive_type) = _vhid_info::get_primitive_map_index_from_compositive_map_index(n_map_index);

        if (!b_compositive_type) {
            continue;
        }
        std::lock_guard<std::mutex> lock(_hid_api_bridge::get_mutex_for_hidapi());
        _hid_api_bridge::_type_map_hid_dev::iterator it = std::end(m_map_hid_dev);
        if (!m_b_ini) {
            continue;
        }

        it = m_map_hid_dev.find(n_primitive_map_index);
        if (it == std::end(m_map_hid_dev)) {
            continue;
        }

        _hid_api_bridge::_crx_worker::type_ptr ptr_worker = std::get<6>(it->second);
        if (!ptr_worker) {
            continue;
        }

        ptr_worker->q_create(n_map_index);

    } while (false);
}

void _hid_api_bridge::_remove_rx_q(int n_map_index)
{
    do {
        int n_primitive_map_index(-1);
        bool b_compositive_type(false);
        std::tie(n_primitive_map_index, b_compositive_type) = _vhid_info::get_primitive_map_index_from_compositive_map_index(n_map_index);

        if (!b_compositive_type) {
            continue;
        }
        std::lock_guard<std::mutex> lock(_hid_api_bridge::get_mutex_for_hidapi());
        _hid_api_bridge::_type_map_hid_dev::iterator it = std::end(m_map_hid_dev);
        if (!m_b_ini) {
            continue;
        }

        it = m_map_hid_dev.find(n_primitive_map_index);
        if (it == std::end(m_map_hid_dev)) {
            continue;
        }

        _hid_api_bridge::_crx_worker::type_ptr ptr_worker = std::get<6>(it->second);
        if (!ptr_worker) {
            continue;
        }

        ptr_worker->q_remove(n_map_index);

    } while (false);
}

bool _hid_api_bridge::_lpu237_ibutton_enable(hid_device* p_dev, bool b_enable)
{
    bool b_result(false);

    do {
        if (p_dev == nullptr) {
            continue;
        }

        long long ll_check_tx_interval_mmsec = get_hid_write_interval_in_child();
        long long ll_check_rx_interval_mmsec = get_hid_read_interval_in_child();

        unsigned char c_cmd = b_enable ? 'F' : 'H';

        int n_try = 100;
		int n_report_out = _mp::_elpusk::_lpu237::const_size_report_out_except_id+1; // 1 is report id

        _mp::type_v_buffer v_tx(n_report_out, 0);
        int n_written = 0;
        int n_totoal_w(0);

		v_tx[1] = c_cmd; // request command

        // TX
        do {
            n_written = hid_write(p_dev, &v_tx[n_totoal_w], v_tx.size()- n_totoal_w);
            if (n_written < 0) {
                // error
                break;
            }

            n_totoal_w += n_written;
            std::this_thread::sleep_for(std::chrono::milliseconds(ll_check_tx_interval_mmsec));
            --n_try;
            if( n_try <= 0) {
                // error
                break;
			}
        } while (n_totoal_w < n_report_out);

        if (n_totoal_w < n_report_out) {
			continue; //error
        }

        // RX . Good - 0xFF
        n_try = 200;
#ifdef _WIN32
        int n_report_in = _mp::_elpusk::_lpu237::const_size_report_in_except_id;
        int n_rx_start = 0;
#else
        int n_report_in = _mp::_elpusk::_lpu237::const_size_report_in_except_id + 1; // 1 is report id
        int n_rx_start = 1;
#endif

        _mp::type_v_buffer v_rx(n_report_in, 0);
        int n_read = 0;
        int n_totoal_r(0);

        do {
            n_read = hid_read(p_dev, &v_rx[n_totoal_r], v_rx.size() - n_totoal_r);
            if (n_read < 0) {
                // error
                break;
            }

			n_totoal_r += n_read;
            std::this_thread::sleep_for(std::chrono::milliseconds(ll_check_rx_interval_mmsec));
            --n_try;
            if (n_try <= 0) {
                // error
                break;
            }
        } while (n_totoal_r < n_report_in);

        if (n_totoal_r < n_report_in) {
            continue; //error
        }

        if( v_rx[n_rx_start] != 'R' || v_rx[n_rx_start+1] != 0xFF) {
			continue; // error
        }

        b_result = true;
    } while (false);
    return b_result;
}

/**
* @generated by Claude on 2024-06-17 : parse hid report descriptor and get report size information.
*/
std::optional<_hid_api_bridge::_type_hid_report_size_map> _hid_api_bridge::_parse_hid_report_size(const uint8_t* desc, int desc_len)
{
    if (!desc || desc_len <= 0)
        return std::nullopt;

    // 파싱 중간 누적용 (bit 단위)
    struct _acc {
        int in_bits = 0;
        int out_bits = 0;
    };
    std::map<uint8_t, _acc> acc_map;   // key = Report ID

    // Global state
    int     cur_size = 0;
    int     cur_count = 0;
    uint8_t cur_id = 0;             // 0 = Report ID 미등장

    int pos = 0;
    while (pos < desc_len) {
        const uint8_t prefix = desc[pos];

        // Long item skip
        if (prefix == 0xFE) {
            if (pos + 2 >= desc_len) break;
            pos += 3 + static_cast<int>(desc[pos + 1]);
            continue;
        }

        const int size_code = prefix & 0x03;
        const int data_size = (size_code < 3) ? size_code : 4;
        const int type = (prefix >> 2) & 0x03;
        const int tag = (prefix >> 4) & 0x0F;

        if (pos + 1 + data_size > desc_len) break;

        uint32_t data = 0;
        for (int i = 0; i < data_size; ++i)
            data |= static_cast<uint32_t>(desc[pos + 1 + i]) << (8 * i);

        if (type == 1) {          // Global
            switch (tag) {
            case 0x7: cur_size = static_cast<int>(data);    break; // Report Size
            case 0x9: cur_count = static_cast<int>(data);    break; // Report Count
            case 0x8: cur_id = static_cast<uint8_t>(data);       // Report ID
                acc_map.try_emplace(cur_id);            break; // entry 사전 등록
            default:  break;
            }
        }
        else if (type == 0) {     // Main
            const int bits = cur_size * cur_count;
            switch (tag) {
            case 0x8: acc_map[cur_id].in_bits += bits; break; // Input
            case 0x9: acc_map[cur_id].out_bits += bits; break; // Output
            default:  break;                                    // Feature/Collection
            }
        }

        pos += 1 + data_size;
    }

    // bit → byte, Report ID byte 보정
    _hid_api_bridge::_type_hid_report_size_map result;
    for (auto& [id, acc] : acc_map) {
        const int id_byte = (id != 0) ? 1 : 0;
        _hid_api_bridge::_hid_report_size_entry e;
        e.id = id;
        e.in_bytes = (acc.in_bits > 0) ? (acc.in_bits + 7) / 8 + id_byte : 0;
        e.out_bytes = (acc.out_bits > 0) ? (acc.out_bits + 7) / 8 + id_byte : 0;
        result[id] = e;
    }
    return result;
}

int _hid_api_bridge::api_get_report_descriptor(int n_primitive_map_index, unsigned char* buf, size_t buf_size)
{
    bool b_found(false);
    _hid_api_bridge::_type_map_hid_dev::iterator it;
    hid_device* p_dev = nullptr;
    std::shared_ptr<std::mutex> ptr_mutex;
    int n_result(-1);

    do {
        std::lock_guard<std::mutex> lock(_hid_api_bridge::get_mutex_for_hidapi());
        it = m_map_hid_dev.find(n_primitive_map_index);
        if (it == std::end(m_map_hid_dev)) {
            continue;
        }
        std::tie(p_dev, std::ignore, std::ignore, std::ignore, ptr_mutex, std::ignore, std::ignore) = it->second;
        b_found = true;
    } while (false);

    do {
        if (!b_found) {
            continue;
        }
        if (!ptr_mutex) {
            continue;
        }

        std::lock_guard<std::mutex> l(*ptr_mutex);
        if (!p_dev) {
            continue;
        }
        n_result = hid_get_report_descriptor(p_dev, buf, buf_size);
    } while (false);

    return n_result;
}

int _hid_api_bridge::api_write(int n_primitive_map_index, const unsigned char* data, size_t length, _mp::type_next_io next)
{
    bool b_found(false);
    _hid_api_bridge::_type_map_hid_dev::iterator it;
    hid_device* p_dev = nullptr;
    std::shared_ptr<std::mutex> ptr_mutex;
    int n_written(-1);

    do {
        if (!m_b_ini) {
            if (m_p_clog) {
                m_p_clog->log_fmt(L"[E] %ls : not m_b_ini.\n", __WFUNCTION__);
            }
            continue;
        }

        std::lock_guard<std::mutex> lock(_hid_api_bridge::get_mutex_for_hidapi());
        it = m_map_hid_dev.find(n_primitive_map_index);
        if (it == std::end(m_map_hid_dev)) {
            continue;
        }
        std::tie(p_dev, std::ignore, std::ignore, std::ignore, ptr_mutex, std::ignore, std::ignore) = it->second;
        b_found = true;
    } while (false);

    do {
        if (!b_found) {
            continue;
        }
        if (!ptr_mutex) {
            continue;
        }

        std::lock_guard<std::mutex> l(*ptr_mutex);
        if (!p_dev) {
            continue;
        }
        *std::get<5>(it->second) = _mp::next_io_none; // 이 값은 rx thread 공유 되므로 reference 로 access 해야 함.

        if (m_p_clog) {
            m_p_clog->log_fmt(L"[I] %ls : write_len = %d.\n", __WFUNCTION__, length);
        }
#if defined(_WIN32) && defined(_DEBUG)
        ATLTRACE(L"[I] %ls : write_len = %d.\n", __WFUNCTION__, length);
#endif

        n_written = hid_write(p_dev, data, length);
        if (n_written < 0) {
            const wchar_t* err = hid_error(p_dev);

            if (m_p_clog) {
                m_p_clog->log_fmt(L"[E] %ls : n_result = %d(%ls).\n", __WFUNCTION__, n_written, err);
            }
#if defined(_WIN32) && defined(_DEBUG)
            ATLTRACE(L"[E] %ls : n_result = %d(%ls).\n", __WFUNCTION__, n_written, err);
#endif
            continue;
        }

        if (length != n_written) {
            if (m_p_clog) {
                m_p_clog->log_fmt(L"[E] %ls : (write_len,n_written) = (%d,%d).\n", __WFUNCTION__, length, n_written);
            }
#if defined(_WIN32) && defined(_DEBUG)
            ATLTRACE(L"[E] %ls : (write_len,n_written) = (%d,%d).\n", __WFUNCTION__, length, n_written);
#endif
            n_written = -1; // treat as error
            continue;
        }

        *std::get<5>(it->second) = next; // 이 값은 rx thread 공유 되므로 reference 로 access 해야 함.

#if defined(_WIN32) && defined(_DEBUG)
        if (next == _mp::next_io_write) {
            ATLTRACE(L"[I] %ls : next IO is write.\n", __WFUNCTION__);
        }
        else if (next == _mp::next_io_read) {
            ATLTRACE(L"[I] %ls : next IO is read.\n", __WFUNCTION__);
        }
        else if (next == _mp::next_io_none) {
            ATLTRACE(L"[I] %ls : next IO is none.\n", __WFUNCTION__);
        }
        else {
            ATLTRACE(L"[I] %ls : unknown code..\n", __WFUNCTION__);
        }

#endif

    } while (false);

    return n_written;
}

int _hid_api_bridge::api_read(int n_map_index, unsigned char* data, size_t length, size_t n_report)
{
    bool b_found(false);
    _hid_api_bridge::_type_map_hid_dev::iterator it;
    hid_device* p_dev = nullptr;
    std::shared_ptr<std::mutex> ptr_mutex;
    _hid_api_bridge::_crx_worker::type_ptr ptr_rx_worker;
    int n_read(-1);

    int n_primitive_map_index(-1);
    bool b_compositive_type(false);

    std::tie(n_primitive_map_index, b_compositive_type) = _vhid_info::get_primitive_map_index_from_compositive_map_index(n_map_index);

    do {
        if (!m_b_ini) {
            if (m_p_clog) {
                m_p_clog->log_fmt(L"[E] %ls : not m_b_ini.\n", __WFUNCTION__);
            }
            continue;
        }

        std::lock_guard<std::mutex> lock(_hid_api_bridge::get_mutex_for_hidapi());
        it = m_map_hid_dev.find(n_primitive_map_index);
        if (it == std::end(m_map_hid_dev)) {
            if (m_p_clog)
                m_p_clog->log_fmt(L"[E] %ls : not found device handle in map.\n", __WFUNCTION__);

#if defined(_WIN32) && defined(_DEBUG)
            ATLTRACE(L"[E] %ls : not found device handle in map.\n", __WFUNCTION__);
#endif
            continue;
        }
        std::tie(p_dev, std::ignore, std::ignore, std::ignore, ptr_mutex, std::ignore, ptr_rx_worker) = it->second;
        b_found = true;
    } while (false);



    _hid_api_bridge::_crx_worker::type_tuple_result_ptr_rx tuple_result_ptr_rx(false,_mp::type_ptr_v_buffer(),std::wstring());

    do {
        if (!b_found) {
            continue;
        }
        if (!ptr_mutex) {
            continue;
        }
        if (!ptr_rx_worker) {
            continue;
        }

        bool b_result(false);
        _mp::type_v_buffer v_rx;
        std::wstring s_msg;

        // 여기서 ptr_mutex 로  lock 걸지 말자, worker q access method 에서 이 것을 가지고 lock 하므로.
        if (!ptr_rx_worker->q_try_pop(n_map_index, b_result,v_rx,s_msg)) {
            n_read = 0; // not yet rx data.
            continue;
        }
        if (!b_result) {
            if (m_p_clog) {
                if (s_msg.empty()) {
                    m_p_clog->log_fmt(L"[E] %ls : without message.\n", __WFUNCTION__);
                }
                else {
                    m_p_clog->log_fmt(L"[E] %ls : %ls.\n", __WFUNCTION__, s_msg.c_str());
                }
            }

#if defined(_WIN32) && defined(_DEBUG)
            if (s_msg.empty()) {
                ATLTRACE(L"[E] %ls : without message.\n", __WFUNCTION__);
            }
            else {
                ATLTRACE(L"[E] %ls : %ls.\n", __WFUNCTION__, s_msg.c_str());
            }
#endif
            continue; //error
        }

        if (data == nullptr || length == 0) {
            if (m_p_clog)
                m_p_clog->log_fmt(L"[E] %ls : none rx buffer.\n", __WFUNCTION__);

#if defined(_WIN32) && defined(_DEBUG)
            ATLTRACE(L"[E] %ls : none rx buffer.\n", __WFUNCTION__);
#endif
            continue;
        }

        if (v_rx.empty()) {
            //zero rx
            n_read = 0; //consider to success
            continue;
        }

        if (v_rx.size() > length) {
            std::copy(v_rx.begin(), v_rx.begin() + length, data);
            n_read = length;
        }
        else {
            std::copy(v_rx.begin(), v_rx.end(), data);
            n_read = v_rx.size();
        }

    } while (false);

    return n_read;
}

const wchar_t* _hid_api_bridge::api_error(int n_primitive_map_index)
{
    bool b_found(false);
    _hid_api_bridge::_type_map_hid_dev::iterator it;
    hid_device* p_dev = nullptr;
    std::shared_ptr<std::mutex> ptr_mutex;
    const wchar_t* ps_result(nullptr);

    do {
        std::lock_guard<std::mutex> lock(_hid_api_bridge::get_mutex_for_hidapi());
        it = m_map_hid_dev.find(n_primitive_map_index);
        if (it == std::end(m_map_hid_dev)) {
            continue;
        }
        std::tie(p_dev, std::ignore, std::ignore, std::ignore, ptr_mutex, std::ignore, std::ignore) = it->second;
        b_found = true;
    } while (false);

    do {
        if (!b_found) {
            continue;
        }
        if (!ptr_mutex) {
            continue;
        }

        std::lock_guard<std::mutex> l(*ptr_mutex);
        if (!p_dev) {
            continue;
        }
        ps_result = hid_error(p_dev);
    } while (false);

    return ps_result;
}

_hid_api_bridge& _hid_api_bridge::set_req_q_check_interval_in_child(long long n_interval_mmsec)
{
	m_atll_req_q_check_interval_mmsec.store(n_interval_mmsec, std::memory_order_relaxed);
    return *this;
}

_hid_api_bridge& _hid_api_bridge::set_hid_write_interval_in_child(long long n_interval_mmsec)
{
	m_atll_hid_write_interval_mmsec.store(n_interval_mmsec, std::memory_order_relaxed);
	return *this;
}
_hid_api_bridge& _hid_api_bridge::set_hid_read_interval_in_child(long long n_interval_mmsec)
{
    m_atll_hid_read_interval_mmsec.store(n_interval_mmsec, std::memory_order_relaxed);
    return *this;
}

long long _hid_api_bridge::get_req_q_check_interval_in_child() const
{
	return m_atll_req_q_check_interval_mmsec.load(std::memory_order_relaxed);
}

long long _hid_api_bridge::get_hid_write_interval_in_child() const
{
    return m_atll_hid_write_interval_mmsec.load(std::memory_order_relaxed);
}
long long _hid_api_bridge::get_hid_read_interval_in_child() const
{
    return m_atll_hid_read_interval_mmsec.load(std::memory_order_relaxed);
}

_hid_api_bridge::_crx_worker::_crx_worker(const _hid_api_bridge::_type_tuple_hid_dev_lock_path& tuple_hid_dev, int n_primitive_index)
    : m_tuple_hid_dev(tuple_hid_dev)
     , m_b_run(false)
    , m_n_primitive_index(n_primitive_index)
{

    _crx_worker::type_ptr_q_ptr_rx ptr_q_ptr_rx(new type_q_ptr_rx());
    m_map_ptr_q_ptr_rx.emplace(
        m_n_primitive_index
        , ptr_q_ptr_rx
    );
#if defined(_WIN32) && defined(_DEBUG)
    ATLTRACE(" ^@@@^ q_create in constructor(0x%x).^@@@^\n", n_primitive_index);
#endif

}

_hid_api_bridge::_crx_worker::~_crx_worker()
{
    stop();
    if (m_ptr_thread) {
        if (m_ptr_thread->joinable()) {
            m_ptr_thread->join();
        }
        m_ptr_thread.reset();
    }

    q_remove();
}

void _hid_api_bridge::_crx_worker::start()
{
    if (!m_ptr_thread) {
        m_b_run = true;
        m_ptr_thread = std::shared_ptr<std::thread>(new std::thread(&_hid_api_bridge::_crx_worker::_worker, this));
#if !defined(_WIN32) && defined(_SET_THREAD_NAME_)
        pthread_setname_np(m_ptr_thread->native_handle(), "_crx_worker::_worker");
#endif
    }   
}
void _hid_api_bridge::_crx_worker::stop()
{
    m_b_run = false;
}

void _hid_api_bridge::_crx_worker::_q_push(
    bool b_result_rx
    , const _mp::type_v_buffer& v_in_report /*= _mp::type_v_buffer()*/
    , const std::wstring& s_debug_msg /*= std::wstring()*/
)
{
    _mp::type_ptr_v_buffer ptr_v_in_report(new _mp::type_v_buffer(v_in_report));
    type_ptr_tuple_result_ptr_rx ptr_tuple_result_ptr_rx(new type_tuple_result_ptr_rx(b_result_rx, ptr_v_in_report, s_debug_msg));

    for (auto item : m_map_ptr_q_ptr_rx) {
        if (item.second) {
            item.second->push_back(ptr_tuple_result_ptr_rx);
        }
    }//end for
}

bool _hid_api_bridge::_crx_worker::q_try_pop(
    int n_map_index
    ,bool& b_out_result
    , _mp::type_v_buffer& v_out_rx
    , std::wstring& s_out_deb_msg
)
{
    bool b_result = false;

    do {
        std::lock_guard<std::mutex> lock(*std::get<4>(m_tuple_hid_dev));
        auto it = m_map_ptr_q_ptr_rx.find(n_map_index);
        if (it == std::end(m_map_ptr_q_ptr_rx)) {
            continue;
        }
        if (!it->second) {
            continue;
        }
        if (it->second->empty()) {
            continue;
        }
        _crx_worker::type_ptr_tuple_result_ptr_rx ptr_tuple_result_ptr_rx = it->second->front();
        it->second->pop_front();
        
        b_out_result = std::get<0>(*ptr_tuple_result_ptr_rx);
        s_out_deb_msg = std::get<2>(*ptr_tuple_result_ptr_rx);
        _mp::type_ptr_v_buffer ptr_rx = std::get<1>(*ptr_tuple_result_ptr_rx);
        if (!ptr_rx) {
            v_out_rx.resize(0);
        }

        v_out_rx.resize(0);
        std::copy(ptr_rx->begin(), ptr_rx->end(), std::back_inserter(v_out_rx)); // deep copy
        
		b_result = true;
    } while (false);
    return b_result;

}

void _hid_api_bridge::_crx_worker::q_clear(int n_map_index)
{
    std::lock_guard<std::mutex> lock(*std::get<4>(m_tuple_hid_dev));
    auto it = m_map_ptr_q_ptr_rx.find(n_map_index);
    if (it != std::end(m_map_ptr_q_ptr_rx)) {
        if (it->second) {
            it->second->clear();
        }
    }
}

void _hid_api_bridge::_crx_worker::q_clear()
{
    std::lock_guard<std::mutex> lock(*std::get<4>(m_tuple_hid_dev));
    for (auto item : m_map_ptr_q_ptr_rx) {
        if (item.second) {
            item.second->clear();
        }
    }//end for
}

void _hid_api_bridge::_crx_worker::q_create(int n_map_index)
{
    std::lock_guard<std::mutex> lock(*std::get<4>(m_tuple_hid_dev));
    auto it = m_map_ptr_q_ptr_rx.find(n_map_index);
    if (it == std::end(m_map_ptr_q_ptr_rx)) {

        _crx_worker::type_ptr_q_ptr_rx ptr_q_ptr_rx(new type_q_ptr_rx());
        m_map_ptr_q_ptr_rx.emplace(
            n_map_index
            , ptr_q_ptr_rx
        );

#if defined(_WIN32) && defined(_DEBUG)
        ATLTRACE(" ^@@@^ q_create(0x%x).^@@@^\n", n_map_index  );
#endif
    }
}

void _hid_api_bridge::_crx_worker::q_remove(int n_map_index)
{
    std::lock_guard<std::mutex> lock(*std::get<4>(m_tuple_hid_dev));
    auto it = m_map_ptr_q_ptr_rx.find(n_map_index);
    if (it != std::end(m_map_ptr_q_ptr_rx)) {
        m_map_ptr_q_ptr_rx.erase(it);
#if defined(_WIN32) && defined(_DEBUG)
        ATLTRACE(" ^@@@^ q_remove(0x%x).^@@@^\n", n_map_index);
#endif

    }
}

void _hid_api_bridge::_crx_worker::q_remove()
{
    std::lock_guard<std::mutex> lock(*std::get<4>(m_tuple_hid_dev));
    m_map_ptr_q_ptr_rx.clear();
}

void _hid_api_bridge::_crx_worker::_worker()
{
    int n_result = 0;
	size_t n_offset = 0;

	hid_device* p_dev = std::get<0>(m_tuple_hid_dev);
	_mp::type_v_buffer v_in_report(std::get<3>(m_tuple_hid_dev)->begin()->second.in_bytes, 0);
    std::mutex &m(*std::get<4>(m_tuple_hid_dev));

    while (m_b_run) {
        do {
            std::lock_guard<std::mutex> lock(m);

            if (*std::get<5>(m_tuple_hid_dev) == _mp::next_io_write) {
                continue;//현재 multi report tx 로 송신 중이면, 수신은 중단해야함.
            }
            bool b_more = false;
            do {
                b_more = false;

                n_result = hid_read(p_dev, &v_in_report[n_offset], v_in_report.size() - n_offset);
                if (n_result == 0) {
                    if (n_offset == 0) {
                        // interval between each other report.
                        continue; // no data read, but no error. it can be treated as success.
                    }

                    // interval between one report.
                    b_more = true; //fast re-read
                    std::this_thread::sleep_for(std::chrono::milliseconds(_crx_worker::_const_rx_sleep_in_one_report_time_msec));
                    continue;
                }
                if (n_result < 0) {
                    n_offset = 0;
                    std::fill(v_in_report.begin(), v_in_report.end(), 0); //reset buffer

                    const wchar_t* err = hid_error(p_dev);
#if defined(_WIN32) && defined(_DEBUG)
                    ATLTRACE(L"[E] %ls : n_result = %d(%ls).\n", __WFUNCTION__, n_result, err);
#endif
                    if (err) {
                        _q_push(false, v_in_report, std::wstring(err));
                    }
                    else {
                        _q_push(false, v_in_report, std::wstring(L"hid_error() isn't error message"));
                    }
                    continue;//exit in one report read while.
                }
                n_offset += n_result;

                if (n_offset < v_in_report.size()) {
                    // interval between one report.
                    b_more = true; //fast re-read
                    std::this_thread::sleep_for(std::chrono::milliseconds(_crx_worker::_const_rx_sleep_in_one_report_time_msec));
                    continue; // not full report read yet. keep reading.
                }
            } while (b_more && m_b_run); // one report reading

            if (n_offset > 0) {
#if defined(_WIN32) && defined(_DEBUG)
                ATLTRACE(L"[I] %ls : [0x%x] : rx size = %d.\n", __WFUNCTION__, m_n_primitive_index, n_result);
#endif

                n_offset = 0; //reset offset for next read
                _q_push(true, v_in_report);
                std::fill(v_in_report.begin(), v_in_report.end(), 0); //reset buffer
            }

        } while (false);

        // usb full speed 기준 최대 폴링 간격 기준
		std::this_thread::sleep_for(std::chrono::milliseconds(_crx_worker::_const_rx_sleep_time_msec));
	}
}