
#include <hid/mp_clibhid.h>
#include <mp_elpusk.h>
#include <mp_coperation.h>

#ifdef _WIN32
#ifdef _DEBUG
#include <atltrace.h>
#endif
#endif

#if !defined(_WIN32) && defined(_SET_THREAD_NAME_)
#include <pthread.h>
#endif

namespace _mp{

    clibhid& clibhid::get_instance()
    {
        static clibhid::type_ptr ptr_obj(std::shared_ptr<clibhid>(new clibhid()));
        return *ptr_obj;
    }

    bool clibhid::is_ini() const
    {
        return m_b_ini;
    }

    void clibhid::set_usb_filter(const _mp::type_set_usb_filter& set_usb_filter)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
		m_set_usb_filter = set_usb_filter;
    }

    void clibhid::set_dev_pluginout_check_interval(long long ll_mmsec)
    {
        m_atll_dev_pluginout_check_interval_mmsec.store( ll_mmsec, std::memory_order_relaxed);
    }

    void clibhid::set_dev_tx_by_api_check_interval(long long ll_mmsec)
    {
        std::lock_guard<std::mutex> lock(m_mutex);

        for (auto item : m_map_pair_ptrs) {
            if (item.second.first) {
                item.second.first->set_tx_by_api_check_interval(ll_mmsec);
            }
        }//
    }

    void clibhid::set_dev_rx_by_api_in_rx_worker_check_interval(long long ll_mmsec)
    {
        std::lock_guard<std::mutex> lock(m_mutex);

        for (auto item : m_map_pair_ptrs) {
            if (item.second.first) {
                item.second.first->set_rx_by_api_in_rx_worker_check_interval(ll_mmsec);
            }
        }//
    }

    void clibhid::set_dev_rx_q_check_interval(long long ll_mmsec)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
			
        for( auto item : m_map_pair_ptrs) {
            if (item.second.first) {
                item.second.first->set_rx_q_check_interval(ll_mmsec);
            }
		}//
    }


    void clibhid::set_callback_pluginout(clibhid::type_callback_pluginout cb, void *p_user)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_cb = cb;
        m_p_user = p_user;
    }

    clibhid_dev_info::type_set clibhid::get_cur_device_set()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_set_cur_dev_info;
    }

    clibhid_dev_info::type_set clibhid::get_removed_device_set()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_set_removed_dev_info;
    }

    clibhid_dev_info::type_set clibhid::get_inserted_device_set()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_set_inserted_dev_info;
    }


    clibhid_dev::type_wptr clibhid::get_device(const clibhid_dev_info & dev_info)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return _get_device(dev_info);
    }
    clibhid_dev::type_wptr clibhid::get_device(const std::string& s_path)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return _get_device(s_path);
    }
    clibhid_dev::type_wptr clibhid::get_device(const std::wstring& sw_path)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return _get_device(sw_path);
    }

    void clibhid::_ini(const chid_bridge::type_ptr& ptr_bridge /*= chid_bridge::type_ptr()*/)
    {
        //
        // for supporting, virtual device. code is create child of _hid_api_bridge class.
        if (!ptr_bridge) {
            m_ptr_hid_api_bridge = std::make_shared<chid_bridge>();//create single instance of virtual hidapi library
        }
        else {
            m_ptr_hid_api_bridge = ptr_bridge; // 이미 생성된 bridge api 사용.
        }

        if (m_ptr_hid_api_bridge->is_ini()) {
            m_b_ini = true;

            // 서버 실행 하고 처음 연결된 장비를 요기서 검토한다.
            clibhid_dev_info::type_set set_cur_dev_info = _get_device_set();
            // set_cur_dev_info 에는 primitive & compositive 모두 들어옴.

            clibhid_dev::type_ptr ptr_dev(nullptr);
            clibhid_dev_info::type_ptr ptr_info(nullptr);

            // map_list_ptr_info : key 는 primtive device path 
            // value : list of key device's compositive(virtual) device clibhid::pair_ptrs
            // the first of value list : MUST BE primtive clibhid::pair_ptrs.
            std::map< std::string, std::list<clibhid::pair_ptrs> > map_list_ptr_info;

            clibhid_dev_info::type_set::iterator it_set = set_cur_dev_info.begin();
            for (; it_set != set_cur_dev_info.end(); ++it_set) {
                ptr_info = std::make_shared<clibhid_dev_info>(*it_set);
                if (!ptr_info) {
                    continue;
                }

                auto pair_r = map_list_ptr_info.emplace(
                    ptr_info->get_primitive_path_by_string()
                    , std::list<clibhid::pair_ptrs>()
                );
                if (ptr_info->get_extra_path_by_string().empty()) {
                    //primitive device 는 front 삽입
                    pair_r.first->second.push_front(std::make_pair(clibhid_dev::type_ptr(), ptr_info));
                }
                else {//compositive device 는 rear 에 삽입
                    pair_r.first->second.push_back(std::make_pair(clibhid_dev::type_ptr(), ptr_info));
                }
            }//end for set

            // 여기서 map_list_ptr_info 의 구조는
            // key 에 string type device path
            // value. primitive type clibhid::pair_ptrs 을 선두로
            // 이 primitive path 를 공유하는 compositive type clibhid::pair_ptrs 의 list
            std::map< std::string, std::list<clibhid::pair_ptrs> >::iterator it_map = map_list_ptr_info.begin();
            for (; it_map != std::end(map_list_ptr_info); ++it_map) {
                if (it_map->second.empty()) {
                    it_map = map_list_ptr_info.erase(it_map);
                    continue;// 여길 올 확률 없을 듯
                }
                if (!it_map->second.front().second) {
                    it_map = map_list_ptr_info.erase(it_map);
                    continue;// 여길 올 확률 없을 듯
                }
                if (!it_map->second.front().second->get_extra_path_by_string().empty()) {
                    // value list 의 처음 요소가 primitive dvice type 아님.
                    it_map = map_list_ptr_info.erase(it_map);
                    continue;// 여길 올 확률 없을 듯
                }
                
                std::list<clibhid::pair_ptrs>::iterator it_list = it_map->second.begin();
                it_list->first = std::make_shared<clibhid_dev>(*(it_list->second), m_ptr_hid_api_bridge.get());// create & open clibhid_dev.
                if (!it_list->first) {
                    it_map = map_list_ptr_info.erase(it_map);
                    continue;// 여길 올 확률 없을 듯
                }
                if (!it_list->first->is_open()) {
                    it_map = map_list_ptr_info.erase(it_map);
                    continue;
                }

                bool b_lpu23x_standard_type(false), b_lpu23x_ibutton_only_type(false);
                bool b_get_lpu23x_type_info(false);

                if (it_list->second->get_vendor_id() == _mp::_elpusk::const_usb_vid) {
                    if (it_list->second->get_product_id() == _mp::_elpusk::_lpu237::const_usb_pid
                        || it_list->second->get_product_id() == _mp::_elpusk::_lpu238::const_usb_pid) {

                        b_get_lpu23x_type_info = it_list->first->is_success_get_lpu23x_type_info();
                        if (b_get_lpu23x_type_info) {
                            b_lpu23x_standard_type = it_list->first->is_standard_lpu23x();
                            b_lpu23x_ibutton_only_type = it_list->first->is_ibutton_only_lpu23x();
                        }
                    }
                }

                m_set_cur_dev_info.insert(*it_list->second);
                m_map_pair_ptrs.emplace(it_map->first, *it_list);// primitive 추가.

                ++it_list;
                for (; it_list != std::end(it_map->second); ++it_list) {
                    if (!b_get_lpu23x_type_info) {
                        //lpu23x 아님
                        m_set_cur_dev_info.insert(*it_list->second);
                        m_map_pair_ptrs.emplace(it_map->first, *it_list);// lpu23x 가 아닌 compositive 추가.
                        continue;
                    }

                    // lpu23x 추가 가능 조건 확인
                    if (b_lpu23x_standard_type) {
                        if (b_lpu23x_ibutton_only_type) {
                            //iButton only.  F type 회로도와 FW 에서 확인 함
                            if (it_list->second->get_type() & _mp::type_bm_dev_lpu200_ibutton) {
                                m_set_cur_dev_info.insert(*it_list->second);
                                m_map_pair_ptrs.emplace(it_map->first, *it_list);// compositive 추가.
                            }
                        }
                        else {//D, E type. MSR + iButton
                            if (it_list->second->get_type() & _mp::type_bm_dev_lpu200_msr) {
                                m_set_cur_dev_info.insert(*it_list->second);
                                m_map_pair_ptrs.emplace(it_map->first, *it_list);// compositive 추가.
                            }
                            if (it_list->second->get_type() & _mp::type_bm_dev_lpu200_ibutton) {
                                m_set_cur_dev_info.insert(*it_list->second);
                                m_map_pair_ptrs.emplace(it_map->first, *it_list);// compositive 추가.
                            }
                        }
                    }
                    else {
                        if (b_lpu23x_ibutton_only_type) {
                            // 회로도와 FW 에서 이 경우는 없음.(묵시적으로 내가 정함)
                        }
                        else {
                            //MSR only
                            if (it_list->second->get_type() & _mp::type_bm_dev_lpu200_msr) {
                                m_set_cur_dev_info.insert(*it_list->second);
                                m_map_pair_ptrs.emplace(it_map->first, *it_list);// compositive 추가.
                            }
                        }
                    }
                }//end for list

            }//end for map

            // 위 코드는 m_map_pair_ptrs 과 m_set_cur_dev_info 설정이 목적.

            //
            m_b_run_th_pluginout = true;
            m_ptr_th_pluginout = std::shared_ptr<std::thread>(new std::thread(clibhid::_worker_pluginout, std::ref(*this)));
#if !defined(_WIN32) && defined(_SET_THREAD_NAME_)
            pthread_setname_np(m_ptr_th_pluginout->native_handle(), "clibhid");
#endif
        }

    }

    bool clibhid::update_dev_set_in_manual()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return _update_dev_set();
    }

    chid_bridge::type_ptr clibhid::get_bridge()
    {
        return m_ptr_hid_api_bridge;
    }

    bool clibhid::consider_to_be_removed(int n_vid, int n_pid, const std::wstring& s_pis)
    {
        bool b_result(false);
        std::lock_guard<std::mutex> lock(m_mutex);
        std::tie(std::ignore,b_result) = m_set_usb_id_considerated_to_remove.insert(std::make_tuple(n_vid, n_pid, s_pis));
        return b_result;
    }

    bool clibhid::cancel_considering_dev_as_removed(int n_vid, int n_pid, const std::wstring& s_pis)
    {
        bool b_result(false);
        std::lock_guard<std::mutex> lock(m_mutex);
        if (n_vid == -1 || n_pid == -1) {
            m_set_usb_id_considerated_to_remove.clear();
            b_result = true;
        }
        else {
            if (m_set_usb_id_considerated_to_remove.erase(std::make_tuple(n_vid, n_pid, s_pis)) > 0) {
                b_result = true;
            }
        }
        return b_result;
    }

    clibhid::clibhid() : 
        m_b_ini(false)
        , m_b_run_th_pluginout(false)
        , m_p_user(NULL)
        , m_cb(nullptr)
        , m_atll_dev_pluginout_check_interval_mmsec(clibhid::_const_default_dev_pluginout_check_interval_mmsec)
        , m_b_manual(false)
    {
    }

    bool clibhid::initialize(bool b_manual)
    {
        m_b_manual = b_manual;
        if (!b_manual) {
            // 기본 값은 자동 처리 모드.
            //setup usb filter
            // 이 필터에 등록된 장치만 관리함.
            //default - support lpu237, lpu238, hidbootloader
            m_set_usb_filter.emplace(_elpusk::const_usb_vid, _elpusk::_lpu237::const_usb_pid, _elpusk::_lpu237::const_usb_inf_hid); //lpu237
            m_set_usb_filter.emplace(_elpusk::const_usb_vid, _elpusk::_lpu238::const_usb_pid, _elpusk::_lpu238::const_usb_inf_hid); //lpu238
            m_set_usb_filter.emplace(_elpusk::const_usb_vid, _elpusk::const_usb_pid_hidbl, _elpusk::const_usb_inf_hidbl); //hidbootloader

            _ini(); //ptr_bridge instance will ne created in _ini()
        }
        else {
            m_ptr_hid_api_bridge = std::make_shared<chid_bridge>();//create single instance of virtual hidapi library

            if (m_ptr_hid_api_bridge->is_ini()) {
                m_b_ini = true;
                //수동 모드에서는 현재 연결된 장비를 얻지 않고
                // 쓰레드로 device plug in.out 을 검사하지 않는다.
            }

        }
        return m_b_ini;
    }

    bool clibhid::initialize(const _mp::type_set_usb_filter& set_usb_filter/* = _mp::type_set_usb_filter()*/)
    {
        m_b_manual = false;
        m_set_usb_filter = set_usb_filter;
        _ini();
        return m_b_ini;
    }

    clibhid::~clibhid()
    {
        if (m_b_ini) {
            if (m_ptr_th_pluginout) {
                m_b_run_th_pluginout = false;
                if (m_ptr_th_pluginout->joinable()) {
                    m_ptr_th_pluginout->join();
                }
            }
        }

        //
        for (auto item : m_map_pair_ptrs) {
            item.second.first.reset();
            item.second.second.reset();
        }//
        m_map_pair_ptrs.clear();

        m_ptr_hid_api_bridge.reset();//remove bridge
    }

    clibhid_dev::type_wptr clibhid::_get_device(const std::string& s_path)
    {
        clibhid_dev::type_wptr wptr;
        do {
            auto it = m_map_pair_ptrs.find(s_path);
            if (it != m_map_pair_ptrs.end()) {
                wptr = it->second.first;
            }
        } while (false);
        return wptr;
    }

    clibhid_dev::type_wptr clibhid::_get_device(const clibhid_dev_info& dev_info)
    {
        return _get_device(dev_info.get_path_by_string());
    }

    clibhid_dev::type_wptr clibhid::_get_device(const std::wstring & sw_path)
    {
        std::string s_path(cstring::get_mcsc_from_unicode(sw_path));
        return _get_device(s_path);
    }

    /**
    * detect device plug in & out
    */
    void clibhid::_worker_pluginout(clibhid& lib)
    {
        clibhid_dev_info::type_set set_dev;
		long long ll_check_interval = clibhid::_const_default_dev_pluginout_check_interval_mmsec;
		int n_reload_cnt = 0;

        while (lib.m_b_run_th_pluginout) {
            do {
                std::lock_guard<std::mutex> lock(lib.m_mutex);
                if (lib._update_dev_set()) {
                    //device list is changed
                    lib._update_device_map();

                    if (lib.m_cb) {//call callback.. for dev_ctl
                        lib.m_cb(lib.m_set_inserted_dev_info, lib.m_set_removed_dev_info, lib.m_set_cur_dev_info, lib.m_p_user);
                    }
                }
                    
            } while (false);

            ++n_reload_cnt;
            if (n_reload_cnt > (2000/ ll_check_interval)) {
                n_reload_cnt = 0;
                auto ll = lib.m_atll_dev_pluginout_check_interval_mmsec.load(std::memory_order_relaxed);
                if (ll_check_interval != ll) {
                    ll_check_interval = ll;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(ll_check_interval));
        }//end while

        std::wstringstream ss;
        ss << std::this_thread::get_id();
        std::wstring s_id = ss.str();
        //_mp::clog::get_instance().log_fmt(L"[I] exit : %ls : id = %ls.\n", __WFUNCTION__, s_id.c_str());<< dead lock

#ifdef _WIN32
#ifdef _DEBUG
        ATLTRACE(L"Exit clibhid::_worker_pluginout().\n");
#endif
#endif
    }

    /**
	* @description - update m_set_removed_dev_info, m_set_inserted_dev_info and m_set_cur_dev_info.
    * ONLY for _worker_pluginout.
	* @return - true - changed, false - not changed.
    */
    bool clibhid::_update_dev_set()
    {
        bool b_changed(false);
        clibhid_dev_info::type_set set_dev;

        do {
            set_dev = _get_device_set();

            //set_dev = m_set_cur_dev_info;//for debugging
            //m_ptr_usb_lib->update_device_list();//for debugging
            //
            if (set_dev.size() == m_set_cur_dev_info.size()) {
                if (set_dev.empty()) {
                    //no connected device
                    m_set_removed_dev_info.clear();	m_set_inserted_dev_info.clear();
                    continue;
                }
                if (set_dev==m_set_cur_dev_info) {
                    //no changned
                    m_set_removed_dev_info.clear();	m_set_inserted_dev_info.clear();
                    continue;
                }
            }

            m_set_removed_dev_info = coperation::subtract<clibhid_dev_info>(m_set_cur_dev_info, set_dev);
            m_set_inserted_dev_info = coperation::subtract<clibhid_dev_info>(set_dev, m_set_cur_dev_info);
            m_set_cur_dev_info = set_dev;

            for (auto item : m_set_removed_dev_info) {
                clog::get_instance().trace(L"T[I] - %ls - removed : (%ls) %ls.\n", __WFUNCTION__, item.get_port_id_string().c_str(), item.get_path_by_wstring().c_str());
                clog::get_instance().log_fmt(L"[I] - %ls - removed : (%ls) %ls.\n", __WFUNCTION__, item.get_port_id_string().c_str(), item.get_path_by_wstring().c_str());
            }
            
            for (auto item : m_set_inserted_dev_info) {
                clog::get_instance().trace(L"T[I] - %ls - inserted : %ls.\n", __WFUNCTION__, item.get_path_by_wstring().c_str());
                clog::get_instance().log_fmt(L"[I] - %ls - inserted : %ls.\n", __WFUNCTION__, item.get_path_by_wstring().c_str());
            }
            
            if (m_set_cur_dev_info.empty()) {
                clog::get_instance().trace(L"T[I] - current : none.\n");
            }
            else {
                for (auto item : m_set_cur_dev_info) {
                    clog::get_instance().trace(L"T[I] - %ls - current : %ls.\n", __WFUNCTION__, item.get_path_by_wstring().c_str());
                }
            }

            //
            b_changed = true;
        } while (false);
        return b_changed;
    }

    clibhid_dev_info::type_set clibhid::_get_device_set()
    {
        clibhid_dev_info::type_set st;

        struct hid_device_info* p_devs = NULL;

        /**
        * don't use the hid_enumerate() of hidapi. it will occur packet-losting. 
        */
        if (!m_ptr_hid_api_bridge) {
            return st;
        }

        //get<0> - std::string, device path,
        //get<1> - unsigned short, usb vendor id,
        //get<2> - unsigned short, usb product id,
        //get<3> - int, usb interface number,
        //get<4> - std::string, extra data
        std::set< std::tuple<std::string, unsigned short, unsigned short, int, std::string> > set_dev;
        set_dev = m_ptr_hid_api_bridge->hid_enumerate();

        int n_v(-1), n_p(-1);
        std::wstring s_pis, ws_path;

        // set 을 clibhid_dev_info set 으로 변경.
        for (auto item : set_dev) {
            n_v = (int)std::get<1>(item);
            n_p = (int)std::get<2>(item);
            ws_path = _mp::cstring::get_unicode_from_mcsc(std::get<0>(item));
            s_pis = _mp::coperation::get_usb_pis_from_path(ws_path) ;
            auto it_c_remove = m_set_usb_id_considerated_to_remove.find(std::make_tuple(n_v, n_p, s_pis));
            if (it_c_remove == std::end(m_set_usb_id_considerated_to_remove)) {
                st.emplace(
                    std::get<0>(item).c_str(),
                    std::get<1>(item),
                    std::get<2>(item),
                    std::get<3>(item),
                    std::get<4>(item)
                );
            }
            else {
                // 제거된 것으로 간주하는 것은 없는 것으로 평가.
            }

        }//end for

        // checks the device critial error 
        clibhid_dev_info::type_set st_must_be_removed;
        bool b_remove(false);
        for (auto item : m_map_pair_ptrs) {
            b_remove = false;

            if (!item.second.first) {
                continue;
            }
            if (item.second.first->is_detect_replugin()) {
                b_remove = true;
            }
            else {
                if (!item.second.second) {
                    continue;
                }
                n_v = (int)item.second.second->get_vendor_id();
                n_p = (int)item.second.second->get_product_id();
                s_pis = item.second.second->get_port_id_string();

                auto it_c_remove = m_set_usb_id_considerated_to_remove.find(std::make_tuple(n_v, n_p, s_pis));
                if (it_c_remove != std::end(m_set_usb_id_considerated_to_remove)) {
                    // 제거된 것으로 간주하는 것은 remove 된 것으로 하자.
                    b_remove = true;
                }
            }

            //m_set_usb_id_considerated_to_remove is protected by m_mutex.

            if (b_remove) {
                //critical error .. remove device forcelly
                // IO 중 removed 로 추정되는 에러가 발생한 장비
                if (item.second.second) {
                    st_must_be_removed.insert(*item.second.second);//제가될 장비 set에 추가.
                }
            }
        }//end for


        // 현재 연결로 확인된 장비 set(st) 에 대한 제거될 장비 set(st_must_be_removed) 의 차집합을 구함.
        clibhid_dev_info::type_set st_after_removed = coperation::subtract<clibhid_dev_info>(st, st_must_be_removed);
        //
        if (!m_set_usb_filter.empty() && !st_after_removed.empty()) {
            //filtering.. 
            clibhid_dev_info::type_set set_union_found;
            std::for_each(std::begin(m_set_usb_filter), std::end(m_set_usb_filter), [&](const type_tuple_usb_filter& filter) {
                clibhid_dev_info::type_set set_found;
                if (clibhid_dev_info::filter_dev_info_set(set_found, st_after_removed, filter) > 0) {
                    set_union_found.insert(std::begin(set_found), std::end(set_found));
                }
                });

            st_after_removed.swap(set_union_found);
        }

        return st_after_removed;
    }

    /**
    * for _worker_pluginout
    * create & remove  device instance of map.
    */
    void clibhid::_update_device_map()
    {
        do {
            if (!m_ptr_hid_api_bridge) {
                continue;
            }

            //remove
            for (auto item : m_set_removed_dev_info) {
                m_map_pair_ptrs.erase(item.get_path_by_string());
            }

            //insert
            for (const clibhid_dev_info & item : m_set_inserted_dev_info) {
                auto ptr_dev = std::make_shared<clibhid_dev>(item, m_ptr_hid_api_bridge.get()); // create & open clibhid_dev.
                if (!ptr_dev) {
                    continue;
                }
                if (!ptr_dev->is_open()) {
                    continue;
                }
                auto ptr_info = std::make_shared< clibhid_dev_info>(item);
                m_map_pair_ptrs.emplace(item.get_path_by_string(), std::make_pair(ptr_dev, ptr_info));

                if (!ptr_info->get_path_by_string().empty()) {
                    continue; // not primitive path.
                }
                if (ptr_info->get_vendor_id() != _mp::_elpusk::const_usb_vid) {
                    continue;
                }
                if (ptr_info->get_product_id() != _mp::_elpusk::_lpu237::const_usb_pid
                    && ptr_info->get_product_id() != _mp::_elpusk::_lpu238::const_usb_pid) {
                    continue;
                }

            }//end for
        } while (false);
    }
}