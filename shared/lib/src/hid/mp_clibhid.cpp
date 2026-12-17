
#include <hid/mp_clibhid.h>
#include <mp_elpusk.h>
#include <mp_coperation.h>

#include <string>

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

        for (auto item_map : m_map_cur_list) {
            for (auto item : item_map.second) {
                if (!item.first) {
                    continue;
                }
                item.first->set_tx_by_api_check_interval(ll_mmsec);
            }//end for
        }//end for
    }

    void clibhid::set_dev_rx_by_api_in_rx_worker_check_interval(long long ll_mmsec)
    {
        std::lock_guard<std::mutex> lock(m_mutex);

        for (auto item_map : m_map_cur_list) {
            for (auto item : item_map.second) {
                if (!item.first) {
                    continue;
                }
                item.first->set_rx_by_api_in_rx_worker_check_interval(ll_mmsec);
            }//end for
        }//end for
    }

    void clibhid::set_dev_rx_q_check_interval(long long ll_mmsec)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
			
        for (auto item_map : m_map_cur_list) {
            for (auto item : item_map.second) {
                if (!item.first) {
                    continue;
                }
                item.first->set_rx_q_check_interval(ll_mmsec);
            }//end for
        }//end for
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
        return _get_cur_device_set();
    }

    clibhid_dev_info::type_set clibhid::get_removed_device_set()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return _get_removed_device_set();
    }

    clibhid_dev_info::type_set clibhid::get_inserted_device_set()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return _get_inserted_device_set();
    }

    clibhid_dev_info::type_set clibhid::_get_cur_device_set()
    {
        clibhid_dev_info::type_set s;

        for (auto item_map : m_map_cur_list) {
            for (auto list_item : item_map.second) {
                if (list_item.second) {
                    s.insert(*list_item.second);
                }
            }
        }//end for
        return s;
    }

    clibhid_dev_info::type_set clibhid::_get_removed_device_set()
    {
        clibhid_dev_info::type_set s;

        for (auto item_map : m_map_removed_list) {
            for (auto list_item : item_map.second) {
                if (list_item.second) {
                    s.insert(*list_item.second);
                }
            }
        }//end for
        return s;
    }

    clibhid_dev_info::type_set clibhid::_get_inserted_device_set()
    {
        clibhid_dev_info::type_set s;

        for (auto item_map : m_map_inserted_list) {
            for (auto list_item : item_map.second) {
                if (list_item.second) {
                    s.insert(*list_item.second);
                }
            }
        }//end for
        return s;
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
        m_map_inserted_list.clear();
        m_map_removed_list.clear();
        m_map_cur_list.clear();

        // for supporting, virtual device. code is create child of _hid_api_bridge class.
        if (!ptr_bridge) {
            m_ptr_hid_api_bridge = std::make_shared<chid_bridge>();//create single instance of virtual hidapi library
        }
        else {
            m_ptr_hid_api_bridge = ptr_bridge; // 이미 생성된 bridge api 사용.
        }

        if (m_ptr_hid_api_bridge->is_ini()) {
            m_b_ini = true;

            ////////////////////////////////////////////////////////////////
            // 서버 실행 하고 처음 연결된 장비를 요기서 검토한다.
            clibhid_dev_info::type_set set_dev = _get_device_set();
            // set_dev 에는 primitive & compositive 모두 들어옴.

            // 여기서 map_list_ptr_info 의 구조는
            // key 에 string type device path
            // value. primitive type clibhid::pair_ptrs 을 선두로
            // 이 primitive path 를 공유하는 compositive type clibhid::pair_ptrs 의 list
            // value 의 second 인 ptr device 는 nullptr 로 설정된다.
            clibhid::_type_map_list_pair_ptrs map_list_ptr_info = clibhid::_change(set_dev);

            // map_list_ptr_info 안 clibhid_dev 를 create & open
            _make_up_for_map_list_pair_ptrs(map_list_ptr_info, m_ptr_hid_api_bridge.get());
            //
            m_map_cur_list = map_list_ptr_info;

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
        for (auto item_map : m_map_cur_list) {
            for (auto item : item_map.second) {
                item.first.reset();
                item.second.reset();
            }//end for
        }//end for

        m_map_cur_list.clear();

        m_ptr_hid_api_bridge.reset();//remove bridge
    }

    clibhid_dev::type_wptr clibhid::_get_device(const std::string& s_path)
    {
        clibhid_dev::type_wptr wptr;
        for (auto item_map : m_map_cur_list) {
            for (auto item : item_map.second) {
                if (!item.second) {
                    continue;
                }
                if (item.second->get_path_by_string().compare(s_path) == 0) {
                    wptr = item.first;
                    return wptr;
                }
            }//end for
        }//end for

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

    clibhid::_type_map_list_pair_ptrs clibhid::_change(const clibhid_dev_info::type_set& set_info)
    {
        _type_map_list_pair_ptrs map_list;

        clibhid_dev_info::type_ptr ptr_info(nullptr);

        clibhid_dev_info::type_set::const_iterator it_set = set_info.cbegin();
        for (; it_set != set_info.cend(); ++it_set) {
            ptr_info = std::make_shared<clibhid_dev_info>(*it_set);
            if (!ptr_info) {
                continue;
            }
            auto pair_r = map_list.emplace(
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
        }//end for set_info

        // primitive 가 없는 요소 삭제.
        clibhid::_type_map_list_pair_ptrs::iterator it_map = map_list.begin();
        for (; it_map != std::end(map_list); ++it_map) {
            if (!it_map->second.front().second->get_extra_path_by_string().empty()) {
                // value list 의 처음 요소가 primitive dvice type 아님.
                it_map = map_list.erase(it_map);
                if (it_map == std::end(map_list)) {
                    break; //exit for
                }
                continue;
            }
        }
        return map_list;
    }

    clibhid_dev_info::type_set clibhid::_change(const clibhid::_type_map_list_pair_ptrs& map_list)
    {
        clibhid_dev_info::type_set set_info;

        clibhid::_type_map_list_pair_ptrs::const_iterator it = map_list.cbegin();

        for (; it != map_list.cend(); ++it) {
            for (auto item : it->second) {
                if (!item.second) {
                    continue;
                }
                //
                set_info.insert(*item.second);
            }//end for list
        }//end for map

        return set_info;
    }

    clibhid::type_map_pair_ptrs clibhid::_change_map_type(const clibhid::_type_map_list_pair_ptrs& map_list)
    {
        clibhid::type_map_pair_ptrs map_pair;

        for (auto item_map : map_list) {
            for (auto item_list : item_map.second) {
                if (item_list.second) {
                    map_pair.emplace(
                        item_list.second->get_path_by_string()
                        , item_list
                    );
                }
            }
        }
        return map_pair;
    }

    bool clibhid::_equal_keys(const clibhid::_type_map_list_pair_ptrs& map_a, const clibhid::_type_map_list_pair_ptrs& map_b)
    {
        bool b_equal(false);

        do {
            if (map_a.size() != map_b.size()) {
                continue;
            }
            //
            b_equal = true;

            for (auto a : map_a) {
                if (map_b.find(a.first) == std::cend(map_b)) {
                    //not found.......
                    // different map
                    b_equal = false;
                    break; //exit for
                }
            }// end for map a
        } while (false);
        return b_equal;
    }

    clibhid::_type_map_list_pair_ptrs clibhid::_subtract(
        const clibhid::_type_map_list_pair_ptrs& map_a
        , const clibhid::_type_map_list_pair_ptrs& map_b
    )
    {
        clibhid::_type_map_list_pair_ptrs map_list(map_a);

        for (auto b : map_b) {
            if (map_list.erase(b.first) > 0) {
                continue; // map_a 삭제된 key 에 대한 value 처리는 불요. 
            }
        }//end for map_b

        return map_list;
    }

    std::pair<size_t, size_t> clibhid::_make_up_for_map_list_pair_ptrs(clibhid::_type_map_list_pair_ptrs& map_list, chid_bridge* p_hid_api_bridge)
    {
        size_t n_added_clibhid_dev(0); // 새로 생성되는데 성공한 장비의 수
        size_t n_removed_clibhid_dev(0); // 오류 또는 논리상 삭제된  장비의 수

        do {
            if (p_hid_api_bridge == nullptr) {
                continue;
            }
            if (map_list.empty()) {
                continue;
            }

            clibhid::_type_map_list_pair_ptrs::iterator it_map = map_list.begin();
            for (; it_map != std::end(map_list); ++it_map) {

                // list 의 처음 요소
                clibhid::_type_list_pair_ptrs::iterator it_list = it_map->second.begin();
                if (!it_list->first) {
                    it_list->first = std::make_shared<clibhid_dev>(*(it_list->second), p_hid_api_bridge);// create & open clibhid_dev.
                    if (!it_list->first->is_open()) {
                        n_removed_clibhid_dev += it_map->second.size();
                        it_map = map_list.erase(it_map);//erase from map
                        if (it_map == std::end(map_list)) {
                            break;//exit for map
                        }
                        continue;//다음 key 처리. open 을 실패하여, 해당 key, value 삭제
                    }
                    else {
                        ++n_added_clibhid_dev;
                    }
                }
                else {
                    //primitive가 이미 생성되어 있음.
                }

                // primitive 가 lpu23x 일 경우 device 가 지원하는 기능을 알아낸다.
                bool b_lpu23x_standard_type(false), b_lpu23x_ibutton_only_type(false);
                bool b_lpu23x_type_info(false);

                if (it_list->second->get_vendor_id() == _mp::_elpusk::const_usb_vid) {
                    if (it_list->second->get_product_id() == _mp::_elpusk::_lpu237::const_usb_pid
                        || it_list->second->get_product_id() == _mp::_elpusk::_lpu238::const_usb_pid) {

                        b_lpu23x_type_info = it_list->first->is_success_get_lpu23x_type_info();
                        if (b_lpu23x_type_info) {
                            b_lpu23x_standard_type = it_list->first->is_standard_lpu23x();
                            b_lpu23x_ibutton_only_type = it_list->first->is_ibutton_only_lpu23x();
                        }
                    }
                }

                // list 의 2번째 요소 부터
                ++it_list;
                for (; it_list != std::end(it_map->second); ) {
                    if (!it_list->first) {
                        it_list->first = std::make_shared<clibhid_dev>(*(it_list->second), p_hid_api_bridge);// create & open clibhid_dev.
                        if (!it_list->first->is_open()) {
                            n_removed_clibhid_dev += it_map->second.size();
                            it_map = map_list.erase(it_map);//erase from map
                            break;//exit for it_list : 다음 key 처리. open 을 실패하여, 해당 key, value 삭제
                        }
                        else {
                            ++n_added_clibhid_dev;
                        }
                    }

                    if (!b_lpu23x_type_info) {
                        //lpu23x 아님
                        ++it_list;
                        continue;
                    }

                    // lpu23x 추가 가능 조건 확인
                    ///////////////////////////////
                    if (it_list->second->get_type() == _mp::type_bm_dev_lpu200_ibutton) {
                        // 가상 장비가 ibutton 장비인 경우
                        if (b_lpu23x_standard_type) {
                            // primitive 장비가 standard type 이면, ibutton 장비를 지원하므로
                        }
                        else {
                            // b_lpu23x_ibutton_only_type 의 상태와 관계없이 primitive 는 ibutton 지원하지 않음
                            ++n_removed_clibhid_dev;
                            it_list = it_map->second.erase(it_list);//erase from list
                            continue;
                        }
                    }
                    else if (it_list->second->get_type() == _mp::type_bm_dev_lpu200_msr) {
                        // 가상 장비가 msr 장비인 경우
                        if (b_lpu23x_standard_type) {
                            if (b_lpu23x_ibutton_only_type) {
                                // primitive 장비가 standard type 이면, ibutton only 가 아니면 MSR 장비를 미지원하므로
                                ++n_removed_clibhid_dev;
                                it_list = it_map->second.erase(it_list);//erase from list
                                continue;
                            }
                            else {
                                // primitive 장비가 standard type 이면, ibutton only 가 아니면 MSR 장비를 지원하므로
                            }
                        }
                        else {
                            if (b_lpu23x_ibutton_only_type) {
                                // 지원하는 경우 없으므로 
                                ++n_removed_clibhid_dev;
                                it_list = it_map->second.erase(it_list);//erase from list
                                continue;
                            }
                            else {
                                // primitive 장비가 MSR 지원하는 경우
                            }
                        }
                    }
                    else if (it_list->second->get_type() == _mp::type_bm_dev_lpu200_scr0) {
                        if (b_lpu23x_standard_type) {
                            if (b_lpu23x_ibutton_only_type) {
                                ++n_removed_clibhid_dev;
                                it_list = it_map->second.erase(it_list);//erase from list
                                continue;
                            }
                            else {
                                // SCR 를 지원하는 특별한 경우. 
                            }
                        }
                        else {
                            ++n_removed_clibhid_dev;
                            it_list = it_map->second.erase(it_list);//erase from list
                            continue;
                        }
                    }
                    else {
                        // primitive device 에서 지원하지 않는 경우이므로 list 에서 삭제
                        ++n_removed_clibhid_dev;
                        it_list = it_map->second.erase(it_list);//erase from list
                        continue;
                    }

                    ++it_list;
                }//end for list

                if (it_map == std::end(map_list)) {
                    break;//exit for map
                }
            }//end for map

        } while (false);

        return std::make_pair(n_added_clibhid_dev, n_removed_clibhid_dev);
    }

    size_t clibhid::_remove_clibhid_dev_from_map(clibhid::_type_map_list_pair_ptrs& map_list)
    {
        size_t n_deleted(0);

        for (auto item_map : map_list) {
            for (auto item : item_map.second) {
                if (!item.second) {
                    continue;
                }

                item.first.reset(); // device info ptr 은 건들지 않고, clibhid_dev::type_ptr 만 삭제.
                ++n_deleted;
            }//end for
        }//end for

        return n_deleted;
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
                    if (lib.m_cb) {//call callback.. for dev_ctl
                        lib.m_cb(
                            lib._get_inserted_device_set()
                            , lib._get_removed_device_set()
                            , lib._get_cur_device_set()
                            , lib.m_p_user
                        );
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
	* @description - update m_map_removed_list, m_map_inserted_list and m_map_cur_list.
    * ONLY for _worker_pluginout.
	* @return - true - changed, false - not changed.
    */
    bool clibhid::_update_dev_set()
    {
        // 수동 모드를 위해 이 곳에서느 ptr clibhid_dev 객체를 생성하면 안됌.
        bool b_changed(false);
        clibhid_dev_info::type_set set_dev;

        do {
            set_dev = _get_device_set();
            // set_dev 에는 primitive & compositive 모두 들어옴.
            // lpu23x 의 경우, 현재 연결된 장비의 기능을 무시하고, 가능한 모든 가상 장비의 device info 까지 들어와서
            // 문제임.

            clibhid::_type_map_list_pair_ptrs map_cur_list = clibhid::_change(set_dev);
            // map_cur_list 의 list 요소의 first ptr clibhid_dev 는 nullptr 로 초기화 되어 있음.
            if (map_cur_list.size() == m_map_cur_list.size()) {// primitive device 개수 크기만 비교
                if (map_cur_list.empty()) {
                    //no connected device
                    m_map_removed_list.clear();
                    m_map_inserted_list.clear();
                    continue;
                }
                // map 의 key 는 primitive device path 이므로 이것들만 전부 같으면,
                // m_map_cur_list 는 변경 사항 없음.
                if (clibhid::_equal_keys(map_cur_list, m_map_cur_list)) {
                    //no changned
                    m_map_removed_list.clear();
                    m_map_inserted_list.clear();
                    continue;
                }
            }

            // m_map_cur_list - map_cur_list
            clibhid_dev_info::type_set set_removed, set_inserted;

            // m_map_removed_list 에는 ptr device 가 아직 유지된다.
            m_map_removed_list = clibhid::_subtract(m_map_cur_list, map_cur_list);
            
            // m_map_inserted_list 에 ptr device instance 를 생성해서 넣어야함.
            // manual 에서는 직접 make up for 하고
            // auto 에서는 아래에서 으로 make up for 한다.
            m_map_inserted_list = clibhid::_subtract(map_cur_list,m_map_cur_list);

            // m_map_cur_list 는 manual 에서는 직접 make up for 하고
            // auto 에서는 아래에서 으로 make up for 한다.
            m_map_cur_list = map_cur_list;
            
            if (m_b_manual) {
            }
            else {
                // 자동 모드의 경우,
                // make up for 후, removed , inserted device & current device 를 표시 한다.

                // removed.  device info ptr 은 건들지 않고, clibhid_dev::type_ptr 만 삭제.
                clibhid::_remove_clibhid_dev_from_map(m_map_removed_list);


                // insert
                //_make_up_for_map_list_pair_ptrs(m_map_inserted_list, m_ptr_hid_api_bridge.get()); // create & open clibhid_dev.
          
                //아래 코드는 기본 적으로 clibhid_dev::type_ptr item 만 건들이므로 insert device info set 에는 영향이 없다.
                // lpu23x 의 경우, 연결된 장비기 가상 장비기능을 지원하지 않으면, m_map_cur_list 에서 삭제된다.
                _make_up_for_map_list_pair_ptrs(m_map_cur_list, m_ptr_hid_api_bridge.get()); // create & open clibhid_dev.

                // m_map_inserted_list 에서도 연결된 장비기 가상 장비기능을 지원하지 않으면 삭제되어야 하므로
                clibhid::_type_map_list_pair_ptrs::iterator it_map_insert = m_map_inserted_list.begin();
                clibhid::_type_map_list_pair_ptrs::iterator it_map_cur;
                for (; it_map_insert != std::end(m_map_inserted_list); ) {
                    it_map_cur = m_map_cur_list.find(it_map_insert->first);
                    if (it_map_cur == std::end(m_map_cur_list)) {
                        // inserted map 에 있는 것이 cur 에 없는 경우.
                        it_map_insert = m_map_inserted_list.erase(it_map_insert);
                        continue; // 다음 insert map item
                    }

                    std::string s_extra_path_insert;
                    bool b_erased_key(false);
                    clibhid::_type_list_pair_ptrs::iterator it_list_insert = it_map_insert->second.begin();
                    for(; it_list_insert != std::end(it_map_insert->second); ) {
                        if (!it_list_insert->second) {
                            // device info 가 없으면
                            it_map_insert = m_map_inserted_list.erase(it_map_insert);
                            b_erased_key = true;
                            break; //exit for list
                        }

                        // 현재 insert list 의 pair 중 clibhid_info ptr 있는 경우.
                        s_extra_path_insert = it_list_insert->second->get_extra_path_by_string();

                        //
                        if (std::find_if(
                            it_map_cur->second.begin()
                            , it_map_cur->second.end()
                            , [&](const clibhid::pair_ptrs& p_cur) ->bool {
                                if (p_cur.second) {
                                    std::string s_extra_path_cur = p_cur.second->get_extra_path_by_string();
                                    if (s_extra_path_insert.compare(s_extra_path_cur) == 0) {
                                        return true;
                                    }
                                    else {
                                        return false;
                                    }
                                }
                                else {
                                    return false;
                                }
                            }
                        ) == std::end(it_map_cur->second)) {
                            // inserted 의 clibhid_info ptr 이 cur 에 없으면
                            it_list_insert = it_map_insert->second.erase(it_list_insert);
                            continue; //다음 insert list 요소.
                        }

                        ++it_list_insert;
                    }//end for list

                    if (b_erased_key) {
                        continue;
                    }
                    ++it_map_insert;
                }//end for map

                ////////////////////
                // dispay info
                set_removed = clibhid::_change(m_map_removed_list);
                for (auto item : set_removed) {
                    clog::get_instance().trace(L"T[I] - %ls - removed : (%ls) %ls.\n", __WFUNCTION__, item.get_port_id_string().c_str(), item.get_path_by_wstring().c_str());
                    clog::get_instance().log_fmt(L"[I] - %ls - removed : (%ls) %ls.\n", __WFUNCTION__, item.get_port_id_string().c_str(), item.get_path_by_wstring().c_str());
                }

                set_inserted = clibhid::_change(m_map_inserted_list);
                for (auto item : set_inserted) {
                    clog::get_instance().trace(L"T[I] - %ls - inserted : %ls.\n", __WFUNCTION__, item.get_path_by_wstring().c_str());
                    clog::get_instance().log_fmt(L"[I] - %ls - inserted : %ls.\n", __WFUNCTION__, item.get_path_by_wstring().c_str());
                }

                auto set_cur = _get_cur_device_set();
                if (set_cur.empty()) {
                    clog::get_instance().trace(L"T[I] - current : none.\n");
                }
                else {
                    if (set_cur.size() != set_inserted.size()) {
                        for (auto item : set_cur) {//for logging
                            clog::get_instance().trace(L"T[I] - %ls - current : %ls.\n", __WFUNCTION__, item.get_path_by_wstring().c_str());
                        }
                    }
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

        for (auto item_map : m_map_cur_list) {
            for (auto item : item_map.second) {
                if (!item.first) {
                    continue;
                }
                if (item.first->is_detect_replugin()) {
                    b_remove = true;
                }
                else {
                    if (!item.second) {
                        continue;
                    }
                    n_v = (int)item.second->get_vendor_id();
                    n_p = (int)item.second->get_product_id();
                    s_pis = item.second->get_port_id_string();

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
                    if (item.second) {
                        st_must_be_removed.insert(*item.second);//제가될 장비 set에 추가.
                    }
                }
            }//end for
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
}